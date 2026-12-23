#pragma once

/*
 * Shadow header for upstream/include/pldmgr.h.
 *
 * Placed ahead of upstream/include on the compiler include path so we inherit
 * every upstream route, version, and constant automatically via #include_next,
 * while redirecting only the storage path macros:
 *
 * - PC build:      -DPLDMGR_DATA_DIR_STR="."          (after chdir to SSD dir)
 * - PS5 USB build: -DPLDMGR_USB_DYNAMIC_ROOT=1        (auto-detects /mnt/usb0..7/pldmgr)
 */
#include_next "pldmgr.h"

#if defined(PLDMGR_USB_DYNAMIC_ROOT)

extern char pldmgr_usb_base_dir[];
extern char pldmgr_usb_autoload_path[];
extern char pldmgr_usb_favorites_path[];
extern char pldmgr_usb_config_path[];
extern char pldmgr_usb_repo_cache_path[];
extern char pldmgr_usb_payloads_dir[];
extern char pldmgr_usb_sources_path[];
extern char pldmgr_usb_payloads_slash[];
extern char pldmgr_usb_self_update_dir[];
extern char pldmgr_usb_layout_marker[];
extern char pldmgr_usb_legacy_map[];

#undef BASE_DATA_DIR
#undef AUTOLOAD_CONFIG_PATH
#undef FAVORITES_CONFIG_PATH
#undef PLDMGR_CONFIG_PATH
#undef REPOSITORY_CACHE_PATH
#undef PAYLOADS_STORAGE_DIR
#undef SOURCES_CONFIG_PATH

#define BASE_DATA_DIR         pldmgr_usb_base_dir
#define AUTOLOAD_CONFIG_PATH  pldmgr_usb_autoload_path
#define FAVORITES_CONFIG_PATH pldmgr_usb_favorites_path
#define PLDMGR_CONFIG_PATH    pldmgr_usb_config_path
#define REPOSITORY_CACHE_PATH pldmgr_usb_repo_cache_path
#define PAYLOADS_STORAGE_DIR  pldmgr_usb_payloads_dir
#define SOURCES_CONFIG_PATH   pldmgr_usb_sources_path

#elif defined(PLDMGR_DATA_DIR_STR)

#undef BASE_DATA_DIR
#undef AUTOLOAD_CONFIG_PATH
#undef FAVORITES_CONFIG_PATH
#undef PLDMGR_CONFIG_PATH
#undef REPOSITORY_CACHE_PATH
#undef PAYLOADS_STORAGE_DIR
#undef SOURCES_CONFIG_PATH

#define BASE_DATA_DIR         PLDMGR_DATA_DIR_STR
#define AUTOLOAD_CONFIG_PATH  PLDMGR_DATA_DIR_STR "/autoload.txt"
#define FAVORITES_CONFIG_PATH PLDMGR_DATA_DIR_STR "/favorites.txt"
#define PLDMGR_CONFIG_PATH    PLDMGR_DATA_DIR_STR "/pldmgr_config.txt"
#define REPOSITORY_CACHE_PATH PLDMGR_DATA_DIR_STR "/repository_cache.json"
#define PAYLOADS_STORAGE_DIR  PLDMGR_DATA_DIR_STR "/payloads"
#define SOURCES_CONFIG_PATH   PLDMGR_DATA_DIR_STR "/sources.json"

#endif /* PLDMGR_USB_DYNAMIC_ROOT / PLDMGR_DATA_DIR_STR */
