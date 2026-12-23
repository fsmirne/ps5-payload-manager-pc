#pragma once

/*
 * Shadow header for upstream/include/pldmgr.h.
 *
 * Placed ahead of upstream/include on the compiler include path so we inherit
 * every upstream route, version, and constant automatically via #include_next,
 * while redirecting only the storage path macros via PLDMGR_DATA_DIR_STR.
 *
 * - PC build:      -DPLDMGR_DATA_DIR_STR="."                (after chdir to SSD dir)
 * - PS5 USB build: -DPLDMGR_DATA_DIR_STR="/mnt/usb0/pldmgr"
 */
#include_next "pldmgr.h"

#ifdef PLDMGR_DATA_DIR_STR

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

#endif /* PLDMGR_DATA_DIR_STR */
