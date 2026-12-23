#pragma once

/*
 * Shadow header for upstream/include/slot.h.
 *
 * On PC builds (PLDMGR_PC_BUILD), redirects slot_open_self_update() to a
 * PC-compatible implementation in host/self_update_pc.c because upstream's
 * open_without_symlinks() assumes PAYLOADS_STORAGE_DIR is an absolute POSIX
 * path starting with '/', whereas PC builds use relative "./payloads".
 *
 * PS5 USB builds (/mnt/usb0/pldmgr) do not define PLDMGR_PC_BUILD and use
 * upstream's untouched implementation.
 */
#include_next "slot.h"

#ifdef PLDMGR_PC_BUILD
#ifdef PLDMGR_COMPILING_UPSTREAM_SLOT
#define slot_open_self_update upstream_slot_open_self_update
#endif
#endif
