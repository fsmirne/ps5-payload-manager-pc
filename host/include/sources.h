#pragma once

/*
 * Shadow header for upstream/include/sources.h.
 *
 * On PC builds (PLDMGR_PC_BUILD), redirects sources_repo_install() and
 * sources_repo_install_nowait() through host/self_update_pc.c so that
 * Payload Manager self-updates pull our PC + PS5-USB release binaries instead
 * of upstream's stock /data/pldmgr ELF — with zero edits to upstream/.
 *
 * PS5 USB builds do not define PLDMGR_PC_BUILD and remain completely untouched.
 */
#include_next "sources.h"

#ifdef PLDMGR_PC_BUILD
#ifdef PLDMGR_COMPILING_UPSTREAM_SOURCES
#define sources_repo_install        upstream_sources_repo_install
#define sources_repo_install_nowait upstream_sources_repo_install_nowait
#else
int upstream_sources_repo_install(const char *source_url, const char *id,
                                  const char *mode, const char *replace_slot,
                                  char *out_json, size_t out_size);
int upstream_sources_repo_install_nowait(const char *source_url, const char *id,
                                         const char *mode, const char *replace_slot,
                                         char *out_json, size_t out_size, int *failure);
#endif
#endif
