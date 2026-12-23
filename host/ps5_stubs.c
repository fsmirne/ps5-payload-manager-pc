/*
 * PC Host Stubs for PS5-only Services
 *
 * Replaces upstream's PS5-specific source files at link time so zero edits are
 * needed inside upstream/.
 */

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#endif

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pldmgr.h"
#include "app_installer.h"
#include "autoload.h"
#include "config.h"
#include "notification.h"
#include "process_mgr.h"
#include "ps5_launcher.h"
#include "shell_ui.h"

/* ── notification.h ─────────────────────────────────────────── */

void pldmgr_notify(const char *fmt, ...) {
    char msg[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);
    pldmgr_log("[NOTIFY] %s\n", msg);
}

/* ── app_installer.h ────────────────────────────────────────── */

int pldmgr_install_app_if_needed(void) {
    return 0;
}

/* ── shell_ui.h ─────────────────────────────────────────────── */

int ps5_browser_running(void) {
    return 0;
}

int ps5_return_to_home(void) {
    return 0;
}

/* ── process_mgr.h ──────────────────────────────────────────── */

size_t process_list_json(char *buf, size_t max_size) {
    if (!buf || max_size < 18) return 0;
    int n = snprintf(buf, max_size, "{\"processes\":[]}");
    return (n > 0 && (size_t)n < max_size) ? (size_t)n : 0;
}

pid_t process_find_pid(const char *name) {
    (void)name;
    return -1;
}

int process_kill(int pid) {
    (void)pid;
    pldmgr_log("[PLDMGR-PC] Process termination is only available on the PS5.\n");
    return -1;
}

/* ── ps5_launcher.h ─────────────────────────────────────────── */

int ps5_launch_elf(const char *path) {
    pldmgr_log("[PLDMGR-PC] Cannot launch '%s' on PC — plug the SSD into your PS5 to run payloads.\n",
               path ? path : "(null)");
    return -1;
}

int ps5_launch_elf_cancellable(const char *path, PayloadLaunchCancelled cancelled, void *context) {
    (void)cancelled;
    (void)context;
    return ps5_launch_elf(path);
}

int ps5_launch_self_update(const char *path) {
    pldmgr_log("[PLDMGR-PC] Ignoring self-update handoff '%s' on PC.\n",
               path ? path : "(null)");
    return -1;
}

int ps5_launch_browser(const char *uri) {
    if (!uri || !uri[0]) return -1;
#ifdef _WIN32
    HINSTANCE res = ShellExecuteA(NULL, "open", uri, NULL, NULL, SW_SHOWNORMAL);
    return ((intptr_t)res > 32) ? 0 : -1;
#elif defined(__APPLE__)
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "open \"%s\" >/dev/null 2>&1 &", uri);
    return system(cmd) == 0 ? 0 : -1;
#else
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "xdg-open \"%s\" >/dev/null 2>&1 &", uri);
    return system(cmd) == 0 ? 0 : -1;
#endif
}

int ps5_kill_disc_player(void) {
    return 0;
}

/* ── autoload.h (passive on PC; keeps autoload.txt synced on renames) ── */

int pldmgr_autoload_start(void) { return 0; }
void pldmgr_autoload_stop(void) {}
void pldmgr_autoload_abort(void) {}
void pldmgr_autoload_reset(void) {}
void pldmgr_autoload_frontend_ready(void) {}

void pldmgr_autoload_get_snapshot(AutoloadSnapshot *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->state = AUTOLOAD_DISABLED;
    out->remaining = -1;
    out->remaining_ms = -1000;
    out->entry_index = -1;
    PldmgrConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    config_read(&cfg);
    out->delay = cfg.autoload_delay;
    out->scan_usb_payloads = cfg.scan_usb_payloads;
}

const char *pldmgr_autoload_state_name(AutoloadState state) {
    switch (state) {
        case AUTOLOAD_DISABLED:  return "disabled";
        case AUTOLOAD_WAITING:   return "waiting";
        case AUTOLOAD_COUNTDOWN: return "countdown";
        case AUTOLOAD_EXECUTING: return "executing";
        case AUTOLOAD_DONE:      return "done";
        case AUTOLOAD_ABORTED:   return "aborted";
        case AUTOLOAD_FAILED:    return "failed";
        default:                 return "disabled";
    }
}

int pldmgr_autoload_get_remaining_seconds(void) { return 0; }
long long pldmgr_autoload_get_remaining_ms(void) { return 0; }

void pldmgr_autoload_get_status(int *total, int *done, char *current) {
    if (total) *total = 0;
    if (done) *done = 0;
    if (current) current[0] = '\0';
}

int pldmgr_autoload_update_config_entry(const char *old_filename, const char *new_filename) {
    return config_update_list_entry(AUTOLOAD_CONFIG_PATH, old_filename, new_filename);
}
