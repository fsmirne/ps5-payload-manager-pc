/*
 * PS5 Payload Manager - Cross-Platform PC Host Entry Point
 *
 * Runs the real upstream Payload Manager HTTP server and storage engine on
 * Windows, macOS, or Linux, targeting a user-selected directory (e.g. an
 * external SSD's `pldmgr/` folder) so an offline PS5 can run directly from it.
 */

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <direct.h>
#include <shellapi.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#include <errno.h>
#include <limits.h>
#include <microhttpd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <curl/curl.h>

#include "pldmgr.h"
#include "config.h"
#include "http_server.h"
#include "log_server.h"
#include "ps5_launcher.h"
#include "repository.h"
#include "slot.h"

/* Defined in upstream/src/http_server.c — set to 0 by /shutdown route */
extern volatile int http_keep_running;

/* Version signature kept for parity with upstream */
volatile const char pldmgr_version_sig[] = "PLDMGR_VER:" MENU_VERSION;

/* Absolute path to the running PC executable (captured before chdir) */
static char g_pc_exe_path[4096] = "";

const char *pldmgr_pc_exe_path(void) {
    return g_pc_exe_path;
}

static void capture_exe_path_and_cleanup_old(const char *argv0) {
#ifdef _WIN32
    DWORD n = GetModuleFileNameA(NULL, g_pc_exe_path, (DWORD)sizeof(g_pc_exe_path));
    if (n == 0 || n >= sizeof(g_pc_exe_path)) {
        g_pc_exe_path[0] = '\0';
        return;
    }
    /* Remove leftover <exe>.old from a previous in-place self-update */
    char old_path[4104];
    int len = snprintf(old_path, sizeof(old_path), "%s.old", g_pc_exe_path);
    if (len > 0 && (size_t)len < sizeof(old_path)) {
        DeleteFileA(old_path);
    }
#elif defined(__APPLE__)
    char raw[4096];
    uint32_t size = (uint32_t)sizeof(raw);
    if (_NSGetExecutablePath(raw, &size) == 0) {
        if (!realpath(raw, g_pc_exe_path)) {
            snprintf(g_pc_exe_path, sizeof(g_pc_exe_path), "%s", raw);
        }
    } else if (argv0 && argv0[0]) {
        if (!realpath(argv0, g_pc_exe_path)) {
            snprintf(g_pc_exe_path, sizeof(g_pc_exe_path), "%s", argv0);
        }
    }
#else
    ssize_t n = readlink("/proc/self/exe", g_pc_exe_path, sizeof(g_pc_exe_path) - 1);
    if (n > 0) {
        g_pc_exe_path[n] = '\0';
    } else if (argv0 && argv0[0]) {
        if (!realpath(argv0, g_pc_exe_path)) {
            snprintf(g_pc_exe_path, sizeof(g_pc_exe_path), "%s", argv0);
        }
    }
#endif
    (void)argv0;
}

static void handle_exit_signal(int sig) {
    (void)sig;
    http_keep_running = 0;
}

static int ensure_directory(const char *path) {
    char tmp[4096];
    size_t len = strlen(path);
    if (len == 0 || len >= sizeof(tmp)) return -1;
    memcpy(tmp, path, len + 1);

    /* Strip trailing slashes (except root like "/" or "E:\") */
    while (len > 1 && (tmp[len - 1] == '/' || tmp[len - 1] == '\\')) {
#ifdef _WIN32
        if (len == 3 && tmp[1] == ':') break;
#endif
        tmp[--len] = '\0';
    }

    for (size_t i = 1; i < len; i++) {
        if (tmp[i] == '/' || tmp[i] == '\\') {
#ifdef _WIN32
            if (i == 2 && tmp[1] == ':') continue;
#endif
            char saved = tmp[i];
            tmp[i] = '\0';
#ifdef _WIN32
            _mkdir(tmp);
#else
            mkdir(tmp, 0755);
#endif
            tmp[i] = saved;
        }
    }
#ifdef _WIN32
    if (_mkdir(tmp) != 0 && errno != EEXIST) {
        struct stat st;
        if (stat(tmp, &st) != 0 || !S_ISDIR(st.st_mode)) return -1;
    }
#else
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
        struct stat st;
        if (stat(tmp, &st) != 0 || !S_ISDIR(st.st_mode)) return -1;
    }
#endif
    return 0;
}

static void print_usage(const char *prog) {
    fprintf(stderr,
            "PS5 Payload Manager PC Edition (upstream v%s)\n"
            "\n"
            "Usage: %s [options]\n"
            "\n"
            "Options:\n"
            "  -d, --data-dir <path>   Target pldmgr data directory (e.g. E:\\pldmgr or /Volumes/PS5SSD/pldmgr)\n"
            "                          Can also be set via PLDMGR_DATA_DIR env var.\n"
            "                          Default: ./pldmgr\n"
            "  -p, --port <port>       HTTP port to listen on (default: %d)\n"
            "      --no-browser        Do not automatically open the web UI in a browser\n"
            "  -h, --help              Show this help message\n",
            MENU_VERSION, prog, MENU_PORT);
}

int main(int argc, char *argv[]) {
#ifdef _WIN32
    /* Match POSIX binary I/O so ELF/BIN payloads and config files never get CRLF-mangled */
    _set_fmode(_O_BINARY);
#endif
    capture_exe_path_and_cleanup_old(argc > 0 ? argv[0] : NULL);

    const char *data_dir = getenv("PLDMGR_DATA_DIR");
    if (!data_dir || !data_dir[0]) data_dir = "pldmgr";

    unsigned short port = MENU_PORT;
    int open_browser = 1;

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "--data-dir") == 0 || strcmp(argv[i], "-d") == 0) && i + 1 < argc) {
            data_dir = argv[++i];
        } else if ((strcmp(argv[i], "--port") == 0 || strcmp(argv[i], "-p") == 0) && i + 1 < argc) {
            long p = strtol(argv[++i], NULL, 10);
            if (p <= 0 || p > 65535) {
                fprintf(stderr, "Error: invalid port number.\n");
                return 1;
            }
            port = (unsigned short)p;
        } else if (strcmp(argv[i], "--no-browser") == 0) {
            open_browser = 0;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        } else {
            fprintf(stderr, "Unknown option: %s\n\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
    }

    if (ensure_directory(data_dir) != 0) {
        fprintf(stderr, "Error: could not create or access data directory '%s': %s\n",
                data_dir, strerror(errno));
        return 1;
    }

#ifdef _WIN32
    if (_chdir(data_dir) != 0) {
#else
    if (chdir(data_dir) != 0) {
#endif
        fprintf(stderr, "Error: could not change into data directory '%s': %s\n",
                data_dir, strerror(errno));
        return 1;
    }

    char resolved_dir[4096] = "";
#ifdef _WIN32
    if (!_getcwd(resolved_dir, sizeof(resolved_dir)))
#else
    if (!getcwd(resolved_dir, sizeof(resolved_dir)))
#endif
        snprintf(resolved_dir, sizeof(resolved_dir), "%s", data_dir);

    curl_global_init(CURL_GLOBAL_DEFAULT);

    printf("============================================================\n");
    printf("  PS5 Payload Manager PC Edition (upstream v%s)\n", MENU_VERSION);
    printf("  Data directory : %s\n", resolved_dir);
    printf("  Web UI         : http://127.0.0.1:%u\n", port);
    printf("  Press Ctrl+C to stop.\n");
    printf("============================================================\n");
    fflush(stdout);

    if (slot_storage_recover() != 0) {
        fprintf(stderr, "[PLDMGR-PC] Storage recovery failed; stopping to preserve payloads.\n");
        curl_global_cleanup();
        return 1;
    }

    slot_migrate_legacy();

    signal(SIGINT, handle_exit_signal);
    signal(SIGTERM, handle_exit_signal);
#ifndef _WIN32
    signal(SIGPIPE, SIG_IGN);
#endif

    log_stream_start();
    struct MHD_Daemon *daemon = MHD_start_daemon(
        MHD_USE_INTERNAL_POLLING_THREAD | MHD_USE_THREAD_PER_CONNECTION | MHD_USE_DEBUG, port,
        NULL, NULL, &http_on_request, NULL,
        MHD_OPTION_NOTIFY_COMPLETED, &http_request_completed, NULL,
        MHD_OPTION_END);

    if (!daemon) {
        log_stream_stop();
        fprintf(stderr, "[PLDMGR-PC] Failed to start HTTP server on port %u.\n", port);
        curl_global_cleanup();
        return 1;
    }

    pldmgr_log("[PLDMGR-PC] Server running on http://127.0.0.1:%u (data: %s)\n",
               port, resolved_dir);

    /* Warm up repository cache if online */
    repository_ensure_fresh(0);

    if (open_browser) {
        char url[128];
        snprintf(url, sizeof(url), "http://127.0.0.1:%u", port);
        ps5_launch_browser(url);
    }

    while (http_keep_running) {
#ifdef _WIN32
        Sleep(100);
#else
        usleep(100000);
#endif
    }

    pldmgr_log("[PLDMGR-PC] Shutting down...\n");
    log_stream_stop();
    MHD_stop_daemon(daemon);
    curl_global_cleanup();
    return 0;
}
