/*
 * PC & Offline-SSD Self-Update Redirect
 *
 * Intercepts `pldmgr` self-update requests from the Official Repository on PC
 * builds and updates BOTH:
 *   1. `pldmgr-usb.elf` -> `<data_dir>/payloads/pldmgr/pldmgr_v<ver>.elf`
 *      (so the companion PS5 USB ELF automatically hands off to the new USB ELF
 *       targeting /mnt/usb0/pldmgr instead of stock /data/pldmgr), and
 *      and replaces any existing `<ssd root>/ps5_autoloader[_<TITLE_ID>]/pldmgr-usb.elf`
 *      so the autoloader launches the new version directly,
 *   2. `pldmgr-pc` -> replaces the running PC executable in place
 *      (on Windows via `<exe>.old` rename-while-running, cleaned up on next
 *       startup by main_pc.c; on macOS/Linux via atomic rename + chmod +x).
 *
 * Both downloads are verified against `checksums.txt` from the matching
 * fsmirne/ps5-payload-manager-pc GitHub Release (and `pldmgr-usb.elf` is also
 * checked for its embedded `PLDMGR_VER:<ver>` marker) before either file is
 * committed.
 */

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "pldmgr.h"
#include "json_helpers.h"
#include "repository.h"
#include "sha256.h"
#include "slot.h"
#include "sources.h"
#include "utils.h"

/* Provided by host/main_pc.c */
extern const char *pldmgr_pc_exe_path(void);

#define PC_RELEASE_BASE_URL_DEFAULT \
    "https://github.com/fsmirne/ps5-payload-manager-pc/releases/download"

#ifdef _WIN32
#define PC_RELEASE_ASSET_NAME "pldmgr-pc-windows-x64.exe"
#elif defined(__APPLE__)
#define PC_RELEASE_ASSET_NAME "pldmgr-pc-macos"
#else
#define PC_RELEASE_ASSET_NAME "pldmgr-pc-linux-x64"
#endif

#define USB_RELEASE_ASSET_NAME "pldmgr-usb.elf"

static pthread_mutex_t pc_self_update_mutex = PTHREAD_MUTEX_INITIALIZER;

static int is_supported_ext(const char *name) {
    const char *ext = name ? strrchr(name, '.') : NULL;
    return ext && (!strcasecmp(ext, ".elf") || !strcasecmp(ext, ".bin"));
}

static int valid_semver_strict(const char *version) {
    const char *p = version;
    if (!p || !*p) return 0;
    if (*p == 'v' || *p == 'V') p++;
    for (int part = 0; part < 3; part++) {
        int digits = 0;
        while (*p >= '0' && *p <= '9') {
            p++;
            if (++digits > 9) return 0;
        }
        if (!digits) return 0;
        if (part < 2 && *p++ != '.') return 0;
    }
    return *p == '\0';
}

/* PC-compatible slot_open_self_update() supporting relative PAYLOADS_STORAGE_DIR */
int slot_open_self_update(const char *path) {
    const char *root = PAYLOADS_STORAGE_DIR "/";
    size_t root_len = strlen(root);
    if (!path || strncmp(path, root, root_len) != 0) return -1;

    const char *dir = path + root_len;
    const char *file = strchr(dir, '/');
    if (!file) return -1;

    size_t dir_len = (size_t)(file - dir);
    if (!((dir_len == 6 && strncasecmp(dir, "pldmgr", 6) == 0) ||
          (dir_len == 15 && strncasecmp(dir, "payload-manager", 15) == 0))) {
        return -1;
    }
    file++;
    if (!*file || strchr(file, '/') || strchr(file, '\\') || strstr(file, "..") ||
        !is_pldmgr_name(file) || !is_supported_ext(file)) {
        return -1;
    }

    int fd = open(path, O_RDONLY | O_NOFOLLOW);
    if (fd < 0) return -1;

    struct stat st;
    unsigned char magic[4];
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
        pread(fd, magic, sizeof(magic), 0) != 4 || memcmp(magic, "\177ELF", 4) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/* Parse standard `sha256sum` output ("<64hex>  <filename>" or "<64hex> *<filename>") */
static int find_checksum_in_manifest(const char *text, const char *filename, char out_hex[65]) {
    if (!text || !filename || !*filename || !out_hex) return -1;
    out_hex[0] = '\0';

    const char *p = text;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (!*p) break;

        const char *line_start = p;
        const char *line_end = p;
        while (*line_end && *line_end != '\n' && *line_end != '\r') line_end++;
        p = line_end;

        size_t line_len = (size_t)(line_end - line_start);
        if (line_len < 66) continue;

        char hex[65];
        memcpy(hex, line_start, 64);
        hex[64] = '\0';
        if (!repository_checksum_valid(hex)) continue;

        const char *name = line_start + 64;
        if (name >= line_end || (*name != ' ' && *name != '\t')) continue;
        while (name < line_end && (*name == ' ' || *name == '\t')) name++;
        if (name < line_end && *name == '*') name++;

        /* Strip optional leading "./" */
        if (name + 2 <= line_end && name[0] == '.' && name[1] == '/') name += 2;

        const char *name_end = line_end;
        while (name_end > name && (name_end[-1] == ' ' || name_end[-1] == '\t')) name_end--;

        size_t name_len = (size_t)(name_end - name);
        if (name_len == strlen(filename) && strncmp(name, filename, name_len) == 0) {
            memcpy(out_hex, hex, 65);
            return 0;
        }
    }
    return -1;
}

/* Extract parent directory of an executable path (without trailing slash) */
static int get_parent_dir(const char *path, char *out, size_t out_size) {
    if (!path || !*path || !out || out_size < 4) return -1;
    const char *last_fwd = strrchr(path, '/');
    const char *last_bwd = strrchr(path, '\\');
    const char *sep = last_fwd;
    if (last_bwd && (!sep || last_bwd > sep)) sep = last_bwd;
    if (!sep) {
        snprintf(out, out_size, ".");
        return 0;
    }
    size_t len = (size_t)(sep - path);
    if (len == 0) {
        snprintf(out, out_size, "/");
        return 0;
    }
#ifdef _WIN32
    if (len == 2 && path[1] == ':') len = 3; /* Keep "C:\" */
#endif
    if (len >= out_size) return -1;
    memcpy(out, path, len);
    out[len] = '\0';
    return 0;
}

static int create_temp_file_in_dir(const char *dir, const char *prefix,
                                   char *out_path, size_t out_size) {
    if (!dir || !prefix || !out_path) return -1;
    size_t dlen = strlen(dir);
    int has_sep = (dlen > 0 && (dir[dlen - 1] == '/' || dir[dlen - 1] == '\\'));
    int n = snprintf(out_path, out_size, "%s%s%sXXXXXX", dir, has_sep ? "" : "/", prefix);
    if (n <= 0 || (size_t)n >= out_size) return -1;
    int fd = mkstemp(out_path);
    if (fd < 0) return -1;
    if (close(fd) != 0) {
        remove(out_path);
        return -1;
    }
    return 0;
}

/* Stage pldmgr-usb.elf into <PAYLOADS_STORAGE_DIR>/pldmgr/pldmgr_v<ver>.elf */
static int commit_usb_self_update(const char *usb_part_path, const char *ver) {
    const char *folder = PAYLOADS_STORAGE_DIR "/pldmgr";
    if (ensure_dir_recursive(folder) != 0) return -1;

    char filename[128];
    snprintf(filename, sizeof(filename), "pldmgr_v%s.elf", ver);

    char dest_path[1024];
    int n = snprintf(dest_path, sizeof(dest_path), "%s/%s", folder, filename);
    if (n <= 0 || (size_t)n >= sizeof(dest_path)) return -1;

    if (rename(usb_part_path, dest_path) != 0) {
        return -1;
    }

    /* Clean up any previous pldmgr_v*.elf files in the same folder */
    DIR *d = opendir(folder);
    if (d) {
        struct dirent *file;
        while ((file = readdir(d)) != NULL) {
            if (strcmp(file->d_name, filename) != 0 &&
                is_pldmgr_name(file->d_name) &&
                is_supported_ext(file->d_name)) {
                char old_elf[1024];
                int m = snprintf(old_elf, sizeof(old_elf), "%s/%s", folder, file->d_name);
                if (m > 0 && (size_t)m < sizeof(old_elf)) {
                    remove(old_elf);
                }
            }
        }
        closedir(d);
    }
    return 0;
}

/* Copy src to a temp file inside dest_dir, then atomically rename it over dest_path */
static int replace_file_atomically(const char *src, const char *dest_dir, const char *dest_path) {
    char tmp[1024];
    if (create_temp_file_in_dir(dest_dir, ".pldmgr-usb-update-", tmp, sizeof(tmp)) != 0) return -1;

    int in = open(src, O_RDONLY);
    int out = open(tmp, O_WRONLY | O_TRUNC);
    int rc = (in >= 0 && out >= 0) ? 0 : -1;
    char buf[64 * 1024];
    while (rc == 0) {
        ssize_t n = read(in, buf, sizeof(buf));
        if (n == 0) break;
        if (n < 0) { rc = -1; break; }
        for (ssize_t off = 0; off < n;) {
            ssize_t w = write(out, buf + off, (size_t)(n - off));
            if (w <= 0) { rc = -1; break; }
            off += w;
        }
    }
    if (out >= 0 && fsync(out) != 0) rc = -1;
    if (in >= 0) close(in);
    if (out >= 0 && close(out) != 0) rc = -1;

    if (rc == 0 && rename(tmp, dest_path) != 0) rc = -1;
    if (rc != 0) remove(tmp);
    return rc;
}

static int is_autoloader_dir_name(const char *name) {
    static const char prefix[] = "ps5_autoloader";
    size_t plen = sizeof(prefix) - 1;
    if (!name || strncasecmp(name, prefix, plen) != 0) return 0;
    /* "ps5_autoloader" or per-title "ps5_autoloader_<TITLE_ID>" */
    return name[plen] == '\0' || name[plen] == '_';
}

/*
 * Replace existing pldmgr-usb.elf copies in the SSD's autoloader folders
 * (<ssd root>/ps5_autoloader[_<TITLE_ID>]/pldmgr-usb.elf) so the autoloader launches the
 * new version directly instead of handing off from the old one.
 *
 * The working directory is the pldmgr data dir (main_pc.c chdir), so the SSD
 * root is "..". Only files that already exist are replaced; nothing is created.
 * Copies on internal /data/ps5_autoloader are unreachable from the PC and keep
 * relying on the staged-ELF handoff. Returns the number of files replaced.
 */
static int replace_autoloader_usb_elves(const char *new_elf_path, const char *ver) {
    const char *ssd_root = "..";
    DIR *root = opendir(ssd_root);
    if (!root) return 0;

    int replaced = 0;
    struct dirent *ent;
    while ((ent = readdir(root)) != NULL) {
        if (!is_autoloader_dir_name(ent->d_name)) continue;

        char dir_path[1024];
        int n = snprintf(dir_path, sizeof(dir_path), "%s/%s", ssd_root, ent->d_name);
        if (n <= 0 || (size_t)n >= sizeof(dir_path)) continue;

        struct stat st;
        if (stat(dir_path, &st) != 0 || !S_ISDIR(st.st_mode)) continue;

        DIR *d = opendir(dir_path);
        if (!d) continue;
        struct dirent *file;
        while ((file = readdir(d)) != NULL) {
            if (strcasecmp(file->d_name, USB_RELEASE_ASSET_NAME) != 0) continue;

            char elf_path[1280];
            int m = snprintf(elf_path, sizeof(elf_path), "%s/%s", dir_path, file->d_name);
            if (m <= 0 || (size_t)m >= sizeof(elf_path)) continue;
            if (stat(elf_path, &st) != 0 || !S_ISREG(st.st_mode)) continue;

            if (replace_file_atomically(new_elf_path, dir_path, elf_path) == 0) {
                pldmgr_log("[PLDMGR-PC] Replaced %s/%s with v%s\n", ent->d_name, file->d_name, ver);
                replaced++;
            } else {
                int err = errno;
                pldmgr_log("[PLDMGR-PC] Warning: could not replace %s/%s (%s); "
                           "the PS5 will hand off to the staged v%s instead.\n",
                           ent->d_name, file->d_name, strerror(err), ver);
            }
        }
        closedir(d);
    }
    closedir(root);
    return replaced;
}

/* Replace the running PC executable in place */
static int commit_pc_self_update(const char *pc_part_path, const char *exe_path) {
    if (!pc_part_path || !exe_path || !*exe_path) return -1;

#ifdef _WIN32
    char old_path[4104];
    int n = snprintf(old_path, sizeof(old_path), "%s.old", exe_path);
    if (n <= 0 || (size_t)n >= sizeof(old_path)) return -1;

    DeleteFileA(old_path);
    if (!MoveFileExA(exe_path, old_path, MOVEFILE_REPLACE_EXISTING)) {
        pldmgr_log("[PLDMGR-PC] Failed to move current executable to .old (err=%lu)\n",
                   (unsigned long)GetLastError());
        return -1;
    }
    if (!MoveFileExA(pc_part_path, exe_path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        pldmgr_log("[PLDMGR-PC] Failed to place new executable (err=%lu); rolling back\n",
                   (unsigned long)GetLastError());
        MoveFileExA(old_path, exe_path, MOVEFILE_REPLACE_EXISTING);
        return -1;
    }
    return 0;
#else
    if (chmod(pc_part_path, 0755) != 0) {
        pldmgr_log("[PLDMGR-PC] chmod failed on new executable: %s\n", strerror(errno));
        return -1;
    }
    if (rename(pc_part_path, exe_path) != 0) {
        pldmgr_log("[PLDMGR-PC] rename failed replacing executable: %s\n", strerror(errno));
        return -1;
    }
    return 0;
#endif
}

static int run_pc_self_update(const char *mode, const char *replace_slot,
                              char *out_json, size_t out_size, int *failure) {
    JsonListBuilder jb = { out_json, out_size, 0, 1, 0 };
    *failure = SOURCES_INSTALL_FAILED;

    if ((mode && mode[0]) || (replace_slot && replace_slot[0])) {
        json_append(&jb, "{\"ok\":false,\"message\":\"Self-updates do not support storage modes\"}");
        return -1;
    }

    const char *exe_path = pldmgr_pc_exe_path();
    if (!exe_path || !exe_path[0]) {
        json_append(&jb, "{\"ok\":false,\"message\":\"Could not determine PC executable path for self-update\"}");
        return -1;
    }

    char exe_dir[4096];
    if (get_parent_dir(exe_path, exe_dir, sizeof(exe_dir)) != 0) {
        json_append(&jb, "{\"ok\":false,\"message\":\"Invalid PC executable directory\"}");
        return -1;
    }

    /* 1. Determine target version from the official repository catalog */
    SourcesCatalogLookup lookup;
    int refreshed = 0;
    int lrc = sources_catalog_lookup(REPOSITORY_SOURCE_URL, "pldmgr", 0, &lookup);
    if (lrc != SOURCES_LOOKUP_FOUND ||
        !valid_semver_strict(lookup.entry.version) ||
        slot_version_compare(lookup.entry.version, MENU_VERSION) <= 0) {
        refreshed = 1;
        lrc = sources_catalog_lookup(REPOSITORY_SOURCE_URL, "pldmgr", 1, &lookup);
    }

    if (lrc != SOURCES_LOOKUP_FOUND) {
        *failure = SOURCES_INSTALL_NOT_IN_CATALOG;
        json_append(&jb, "{\"ok\":false,\"message\":\"Payload Manager release not found in official repository\"}");
        return -1;
    }

    if (!valid_semver_strict(lookup.entry.version) ||
        slot_version_compare(lookup.entry.version, MENU_VERSION) <= 0) {
        json_append(&jb, "{\"ok\":false,\"message\":\"Already up to date\"}");
        return -1;
    }

    const char *ver = lookup.entry.version;
    if (ver[0] == 'v' || ver[0] == 'V') ver++;

    char existing_path[1024], pending_ver[64];
    if (repository_check_self_update(existing_path, sizeof(existing_path),
                                     pending_ver, sizeof(pending_ver)) &&
        slot_version_compare(ver, pending_ver) <= 0) {
        json_append(&jb, "{\"ok\":false,\"message\":\"Update v%s is already staged — restart Payload Manager\"}",
                    pending_ver);
        return -1;
    }

    /* 2. Fetch checksums.txt from our matching PC/USB GitHub Release */
    const char *base_override = getenv("PLDMGR_PC_RELEASE_BASE_URL");
    const char *release_base = (base_override && base_override[0])
                                   ? base_override
                                   : PC_RELEASE_BASE_URL_DEFAULT;

    char checksums_url[1024], usb_url[1024], pc_url[1024];
    snprintf(checksums_url, sizeof(checksums_url), "%s/v%s/checksums.txt", release_base, ver);
    snprintf(usb_url, sizeof(usb_url), "%s/v%s/%s", release_base, ver, USB_RELEASE_ASSET_NAME);
    snprintf(pc_url, sizeof(pc_url), "%s/v%s/%s", release_base, ver, PC_RELEASE_ASSET_NAME);

    if (ensure_dir_recursive(PAYLOADS_STORAGE_DIR) != 0) {
        json_append(&jb, "{\"ok\":false,\"message\":\"Failed to create storage directory\"}");
        return -1;
    }

    char checksums_tmp[768] = "";
    char usb_tmp[768] = "";
    char pc_tmp[4096] = "";
    char *checksums_text = NULL;
    size_t checksums_size = 0;

    if (create_temp_file_in_dir(PAYLOADS_STORAGE_DIR, ".pc-checksums-",
                                checksums_tmp, sizeof(checksums_tmp)) != 0) {
        json_append(&jb, "{\"ok\":false,\"message\":\"Failed to create temporary checksum file\"}");
        return -1;
    }

    pldmgr_log("[PLDMGR-PC] Checking PC/USB release v%s: %s\n", ver, checksums_url);
    if (download_to_file_limited(checksums_url, checksums_tmp, 64 * 1024) != 0 ||
        read_file_text(checksums_tmp, &checksums_text, &checksums_size) != 0 ||
        !checksums_text) {
        remove(checksums_tmp);
        free(checksums_text);
        *failure = SOURCES_INSTALL_DOWNLOAD_FAILED;
        json_append(&jb,
                    "{\"ok\":false,\"message\":\"PC/USB release v%s is not published yet. Please try again later.\"}",
                    ver);
        return -1;
    }
    remove(checksums_tmp);

    char expected_usb_sha[65], expected_pc_sha[65];
    int got_usb = find_checksum_in_manifest(checksums_text, USB_RELEASE_ASSET_NAME, expected_usb_sha);
    int got_pc = find_checksum_in_manifest(checksums_text, PC_RELEASE_ASSET_NAME, expected_pc_sha);
    free(checksums_text);

    if (got_usb != 0 || got_pc != 0) {
        *failure = SOURCES_INSTALL_DOWNLOAD_FAILED;
        json_append(&jb, "{\"ok\":false,\"message\":\"Release checksums.txt is missing PC or USB binary entry\"}");
        return -1;
    }

    /* 3. Download & verify pldmgr-usb.elf */
    if (create_temp_file_in_dir(PAYLOADS_STORAGE_DIR, ".pc-usb-update-",
                                usb_tmp, sizeof(usb_tmp)) != 0) {
        json_append(&jb, "{\"ok\":false,\"message\":\"Failed to stage USB ELF download\"}");
        return -1;
    }

    pldmgr_log("[PLDMGR-PC] Downloading %s...\n", usb_url);
    if (download_to_file(usb_url, usb_tmp) != 0) {
        remove(usb_tmp);
        *failure = SOURCES_INSTALL_DOWNLOAD_FAILED;
        json_append(&jb, "{\"ok\":false,\"message\":\"Failed to download pldmgr-usb.elf v%s\"}", ver);
        return -1;
    }

    char actual_usb_sha[65];
    if (compute_sha256_file(usb_tmp, actual_usb_sha) != 0 ||
        strcasecmp(actual_usb_sha, expected_usb_sha) != 0) {
        remove(usb_tmp);
        *failure = SOURCES_INSTALL_DOWNLOAD_FAILED;
        json_append(&jb, "{\"ok\":false,\"message\":\"Checksum mismatch for pldmgr-usb.elf v%s\"}", ver);
        return -1;
    }

    int usb_fd = open(usb_tmp, O_RDONLY | O_NOFOLLOW);
    char embedded_ver[64] = "";
    int ver_ok = (usb_fd >= 0 &&
                  repository_self_update_version_fd(usb_fd, embedded_ver, sizeof(embedded_ver)) == 0 &&
                  slot_version_compare(embedded_ver, ver) == 0);
    if (usb_fd >= 0) close(usb_fd);
    if (!ver_ok) {
        remove(usb_tmp);
        *failure = SOURCES_INSTALL_DOWNLOAD_FAILED;
        json_append(&jb, "{\"ok\":false,\"message\":\"Downloaded pldmgr-usb.elf version marker did not match v%s\"}",
                    ver);
        return -1;
    }

    /* 4. Download & verify pldmgr-pc into the executable's own directory */
    if (create_temp_file_in_dir(exe_dir, ".pldmgr-pc-update-",
                                pc_tmp, sizeof(pc_tmp)) != 0) {
        remove(usb_tmp);
        json_append(&jb, "{\"ok\":false,\"message\":\"Cannot write update into PC binary directory (check permissions)\"}");
        return -1;
    }

    pldmgr_log("[PLDMGR-PC] Downloading %s...\n", pc_url);
    if (download_to_file(pc_url, pc_tmp) != 0) {
        remove(usb_tmp);
        remove(pc_tmp);
        *failure = SOURCES_INSTALL_DOWNLOAD_FAILED;
        json_append(&jb, "{\"ok\":false,\"message\":\"Failed to download %s v%s\"}",
                    PC_RELEASE_ASSET_NAME, ver);
        return -1;
    }

    char actual_pc_sha[65];
    if (compute_sha256_file(pc_tmp, actual_pc_sha) != 0 ||
        strcasecmp(actual_pc_sha, expected_pc_sha) != 0) {
        remove(usb_tmp);
        remove(pc_tmp);
        *failure = SOURCES_INSTALL_DOWNLOAD_FAILED;
        json_append(&jb, "{\"ok\":false,\"message\":\"Checksum mismatch for %s v%s\"}",
                    PC_RELEASE_ASSET_NAME, ver);
        return -1;
    }

    /* 5. Commit both updates: replace PC binary first (most likely to fail on
     *    read-only install dirs), then stage pldmgr-usb.elf on the SSD. */
    if (commit_pc_self_update(pc_tmp, exe_path) != 0) {
        remove(usb_tmp);
        remove(pc_tmp);
        json_append(&jb, "{\"ok\":false,\"message\":\"Failed to replace PC executable (check file permissions)\"}");
        return -1;
    }

    if (commit_usb_self_update(usb_tmp, ver) != 0) {
        remove(usb_tmp);
        pldmgr_log("[PLDMGR-PC] Warning: PC binary updated to v%s, but staging pldmgr-usb.elf failed.\n", ver);
        json_append(&jb, "{\"ok\":false,\"message\":\"PC binary updated, but failed to stage pldmgr-usb.elf on SSD\"}");
        return -1;
    }

    /* 6. Also replace pldmgr-usb.elf in the SSD's autoloader folder(s), if present.
     *    Best effort: the staged ELF above still covers any copy we can't reach. */
    char staged_usb[1024];
    snprintf(staged_usb, sizeof(staged_usb), "%s/pldmgr/pldmgr_v%s.elf", PAYLOADS_STORAGE_DIR, ver);
    int replaced = replace_autoloader_usb_elves(staged_usb, ver);
    if (replaced == 0) {
        pldmgr_log("[PLDMGR-PC] No pldmgr-usb.elf found in a ps5_autoloader folder on the SSD; "
                   "the PS5 will hand off to the staged v%s.\n", ver);
    }

    pldmgr_log("[PLDMGR-PC] Updated both pldmgr-pc and pldmgr-usb.elf to v%s. Restart to apply.\n", ver);
    json_append(&jb,
                "{\"ok\":true,\"self_update\":true,\"restart_required\":true,\"refreshed\":%s}",
                refreshed ? "true" : "false");
    return jb.error ? -1 : 0;
}

static int is_official_self_update_request(const char *source_url, const char *id) {
    if (!id || !id[0]) return 0;
    char safe_id[128];
    slot_slug(id, safe_id, sizeof(safe_id));
    if (strcmp(safe_id, "pldmgr") != 0) return 0;

    if (!source_url || !source_url[0] ||
        strcmp(source_url, "official") == 0 ||
        is_pldmgr_official_source(source_url)) {
        return 1;
    }
    return 0;
}

int sources_repo_install(const char *source_url, const char *id,
                         const char *mode, const char *replace_slot,
                         char *out_json, size_t out_size) {
    if (!is_official_self_update_request(source_url, id)) {
        return upstream_sources_repo_install(source_url, id, mode, replace_slot, out_json, out_size);
    }
    pthread_mutex_lock(&pc_self_update_mutex);
    int failure = 0;
    int rc = run_pc_self_update(mode, replace_slot, out_json, out_size, &failure);
    pthread_mutex_unlock(&pc_self_update_mutex);
    return rc;
}

int sources_repo_install_nowait(const char *source_url, const char *id,
                                const char *mode, const char *replace_slot,
                                char *out_json, size_t out_size, int *failure) {
    if (!is_official_self_update_request(source_url, id)) {
        return upstream_sources_repo_install_nowait(source_url, id, mode, replace_slot,
                                                    out_json, out_size, failure);
    }
    int local_failure = 0;
    int *fail_ptr = failure ? failure : &local_failure;
    if (pthread_mutex_trylock(&pc_self_update_mutex) != 0) {
        if (out_json && out_size) out_json[0] = '\0';
        *fail_ptr = SOURCES_INSTALL_BUSY;
        return -1;
    }
    int rc = run_pc_self_update(mode, replace_slot, out_json, out_size, fail_ptr);
    pthread_mutex_unlock(&pc_self_update_mutex);
    return rc;
}
