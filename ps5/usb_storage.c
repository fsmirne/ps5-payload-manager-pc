/*
 * PS5 USB Storage Auto-Detection (for pldmgr-usb.elf)
 *
 * Scans /mnt/usb0 .. /mnt/usb7 before main() runs so the external payload SSD
 * is found automatically even when other USB drives are plugged in ahead of it.
 *
 * Priority:
 *   1. First /mnt/usb<N>/pldmgr containing a `payloads` directory or any
 *      Payload Manager config file (pldmgr_config.txt, autoload.txt, sources.json).
 *   2. First existing /mnt/usb<N>/pldmgr directory.
 *   3. First mounted /mnt/usb<N> directory (for a brand-new SSD).
 *   4. Fallback to /mnt/usb0/pldmgr.
 */

#include <stdio.h>
#include <sys/stat.h>

#ifndef PLDMGR_USB_SCAN_PREFIX
#define PLDMGR_USB_SCAN_PREFIX "/mnt/usb"
#endif

#ifndef PLDMGR_USB_MAX_SLOTS
#define PLDMGR_USB_MAX_SLOTS 8
#endif

char pldmgr_usb_base_dir[128]        = PLDMGR_USB_SCAN_PREFIX "0/pldmgr";
char pldmgr_usb_autoload_path[160]   = PLDMGR_USB_SCAN_PREFIX "0/pldmgr/autoload.txt";
char pldmgr_usb_favorites_path[160]  = PLDMGR_USB_SCAN_PREFIX "0/pldmgr/favorites.txt";
char pldmgr_usb_config_path[160]     = PLDMGR_USB_SCAN_PREFIX "0/pldmgr/pldmgr_config.txt";
char pldmgr_usb_repo_cache_path[160] = PLDMGR_USB_SCAN_PREFIX "0/pldmgr/repository_cache.json";
char pldmgr_usb_payloads_dir[160]    = PLDMGR_USB_SCAN_PREFIX "0/pldmgr/payloads";
char pldmgr_usb_sources_path[160]    = PLDMGR_USB_SCAN_PREFIX "0/pldmgr/sources.json";
char pldmgr_usb_payloads_slash[160]  = PLDMGR_USB_SCAN_PREFIX "0/pldmgr/payloads/";
char pldmgr_usb_self_update_dir[160] = PLDMGR_USB_SCAN_PREFIX "0/pldmgr/payloads/pldmgr";
char pldmgr_usb_layout_marker[160]   = PLDMGR_USB_SCAN_PREFIX "0/pldmgr/payloads/.layout";
char pldmgr_usb_legacy_map[160]      = PLDMGR_USB_SCAN_PREFIX "0/pldmgr/payloads/.legacy_paths.json";

static int is_dir(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static int is_file(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static int has_pldmgr_data(const char *base) {
    char p[192];
    snprintf(p, sizeof(p), "%s/payloads", base);
    if (is_dir(p)) return 1;
    snprintf(p, sizeof(p), "%s/pldmgr_config.txt", base);
    if (is_file(p)) return 1;
    snprintf(p, sizeof(p), "%s/autoload.txt", base);
    if (is_file(p)) return 1;
    snprintf(p, sizeof(p), "%s/sources.json", base);
    if (is_file(p)) return 1;
    return 0;
}

static void set_usb_paths(int slot) {
    snprintf(pldmgr_usb_base_dir, sizeof(pldmgr_usb_base_dir),
             PLDMGR_USB_SCAN_PREFIX "%d/pldmgr", slot);
    snprintf(pldmgr_usb_autoload_path, sizeof(pldmgr_usb_autoload_path),
             "%s/autoload.txt", pldmgr_usb_base_dir);
    snprintf(pldmgr_usb_favorites_path, sizeof(pldmgr_usb_favorites_path),
             "%s/favorites.txt", pldmgr_usb_base_dir);
    snprintf(pldmgr_usb_config_path, sizeof(pldmgr_usb_config_path),
             "%s/pldmgr_config.txt", pldmgr_usb_base_dir);
    snprintf(pldmgr_usb_repo_cache_path, sizeof(pldmgr_usb_repo_cache_path),
             "%s/repository_cache.json", pldmgr_usb_base_dir);
    snprintf(pldmgr_usb_payloads_dir, sizeof(pldmgr_usb_payloads_dir),
             "%s/payloads", pldmgr_usb_base_dir);
    snprintf(pldmgr_usb_sources_path, sizeof(pldmgr_usb_sources_path),
             "%s/sources.json", pldmgr_usb_base_dir);
    snprintf(pldmgr_usb_payloads_slash, sizeof(pldmgr_usb_payloads_slash),
             "%s/payloads/", pldmgr_usb_base_dir);
    snprintf(pldmgr_usb_self_update_dir, sizeof(pldmgr_usb_self_update_dir),
             "%s/payloads/pldmgr", pldmgr_usb_base_dir);
    snprintf(pldmgr_usb_layout_marker, sizeof(pldmgr_usb_layout_marker),
             "%s/payloads/.layout", pldmgr_usb_base_dir);
    snprintf(pldmgr_usb_legacy_map, sizeof(pldmgr_usb_legacy_map),
             "%s/payloads/.legacy_paths.json", pldmgr_usb_base_dir);
}

__attribute__((constructor))
void pldmgr_usb_detect_root(void) {
    char candidate[128];

    /* Pass 1: Drive with an existing pldmgr/ directory containing data */
    for (int i = 0; i < PLDMGR_USB_MAX_SLOTS; i++) {
        snprintf(candidate, sizeof(candidate), PLDMGR_USB_SCAN_PREFIX "%d/pldmgr", i);
        if (is_dir(candidate) && has_pldmgr_data(candidate)) {
            set_usb_paths(i);
            return;
        }
    }

    /* Pass 2: Any drive with an existing pldmgr/ directory */
    for (int i = 0; i < PLDMGR_USB_MAX_SLOTS; i++) {
        snprintf(candidate, sizeof(candidate), PLDMGR_USB_SCAN_PREFIX "%d/pldmgr", i);
        if (is_dir(candidate)) {
            set_usb_paths(i);
            return;
        }
    }

    /* Pass 3: First mounted USB drive */
    for (int i = 0; i < PLDMGR_USB_MAX_SLOTS; i++) {
        snprintf(candidate, sizeof(candidate), PLDMGR_USB_SCAN_PREFIX "%d", i);
        if (is_dir(candidate)) {
            set_usb_paths(i);
            return;
        }
    }

    /* Fallback: /mnt/usb0/pldmgr */
    set_usb_paths(0);
}
