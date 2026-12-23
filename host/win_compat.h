#ifndef PLDMGR_WIN_COMPAT_H
#define PLDMGR_WIN_COMPAT_H

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <direct.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0
#endif

#ifndef O_DIRECTORY
#define O_DIRECTORY 0x40000000
#endif

#ifndef O_NONBLOCK
#define O_NONBLOCK 0
#endif

/* POSIX 2-arg mkdir -> Windows 1-arg _mkdir */
static inline int pldmgr_win_mkdir(const char *path, unsigned int mode) {
    (void)mode;
    return _mkdir(path);
}
#define mkdir(path, mode) pldmgr_win_mkdir((path), (mode))

/* lstat -> stat (symlinks are not used on FAT32/exFAT SSDs) */
#ifndef lstat
#define lstat(path, buf) stat((path), (buf))
#endif

/* fsync -> _commit (ignore directories where _commit is unsupported) */
static inline int pldmgr_win_fsync(int fd) {
    if (fd < 0) return -1;
    if (_commit(fd) != 0) {
        if (errno == EBADF || errno == EINVAL) return 0;
        return -1;
    }
    return 0;
}
#define fsync(fd) pldmgr_win_fsync((fd))

/* POSIX rename overwrites an existing destination; Windows MoveFileExA does too */
static inline int pldmgr_win_rename(const char *oldpath, const char *newpath) {
    if (MoveFileExA(oldpath, newpath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return 0;
    }
    /* Directory replacement fallback when destination is an existing directory */
    if (MoveFileA(oldpath, newpath)) {
        return 0;
    }
    errno = EACCES;
    return -1;
}
#define rename(a, b) pldmgr_win_rename((a), (b))

/* realpath -> _fullpath with forward slashes */
static inline char *pldmgr_win_realpath(const char *path, char *resolved_path) {
    char *out = resolved_path ? resolved_path : (char *)malloc(PATH_MAX);
    if (!out) return NULL;
    if (!_fullpath(out, path, PATH_MAX)) {
        if (!resolved_path) free(out);
        return NULL;
    }
    for (char *p = out; *p; p++) {
        if (*p == '\\') *p = '/';
    }
    struct stat st;
    if (stat(out, &st) != 0) {
        if (!resolved_path) free(out);
        return NULL;
    }
    return out;
}
#define realpath(path, resolved) pldmgr_win_realpath((path), (resolved))

/* mkstemp implementation for Windows */
static inline int pldmgr_win_mkstemp(char *tmpl) {
    size_t len = strlen(tmpl);
    if (len < 6 || strcmp(tmpl + len - 6, "XXXXXX") != 0) {
        errno = EINVAL;
        return -1;
    }
    static const char chars[] = "abcdefghijklmnopqrstuvwxyz0123456789";
    unsigned long seed = (unsigned long)GetTickCount() ^ (unsigned long)GetCurrentProcessId() ^ (unsigned long)GetCurrentThreadId();
    for (int attempt = 0; attempt < 1000; attempt++) {
        unsigned long v = seed + (unsigned long)attempt * 2654435761UL;
        for (int i = 0; i < 6; i++) {
            tmpl[len - 6 + i] = chars[v % (sizeof(chars) - 1)];
            v /= (sizeof(chars) - 1);
        }
        int fd = _open(tmpl, _O_CREAT | _O_EXCL | _O_RDWR | _O_BINARY, _S_IREAD | _S_IWRITE);
        if (fd >= 0) return fd;
        if (errno != EEXIST) return -1;
    }
    errno = EEXIST;
    return -1;
}
#define mkstemp(tmpl) pldmgr_win_mkstemp((tmpl))

/* openat / pread stubs (only referenced by PS5-only payload launching paths in slot.c) */
static inline int pldmgr_win_openat(int dirfd, const char *pathname, int flags, ...) {
    (void)dirfd; (void)pathname; (void)flags;
    errno = ENOSYS;
    return -1;
}
#define openat pldmgr_win_openat

/* POSIX pread implementation for Windows (preserves file pointer offset) */
static inline ssize_t pldmgr_win_pread(int fd, void *buf, size_t count, long long offset) {
    if (fd < 0 || !buf || offset < 0) {
        errno = EINVAL;
        return -1;
    }
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    if (h == INVALID_HANDLE_VALUE) {
        errno = EBADF;
        return -1;
    }
    LARGE_INTEGER zero = {0}, orig = {0};
    if (!SetFilePointerEx(h, zero, &orig, FILE_CURRENT)) {
        errno = EBADF;
        return -1;
    }
    LARGE_INTEGER target;
    target.QuadPart = offset;
    if (!SetFilePointerEx(h, target, NULL, FILE_BEGIN)) {
        errno = EINVAL;
        return -1;
    }
    DWORD to_read = (count > (size_t)0x7FFFFFFF) ? (DWORD)0x7FFFFFFF : (DWORD)count;
    DWORD got = 0;
    BOOL ok = ReadFile(h, buf, to_read, &got, NULL);
    SetFilePointerEx(h, orig, NULL, FILE_BEGIN);
    if (!ok) {
        DWORD err = GetLastError();
        if (err == ERROR_HANDLE_EOF) return 0;
        errno = EIO;
        return -1;
    }
    return (ssize_t)got;
}
#define pread pldmgr_win_pread

/* Force binary mode on Windows open(), and emulate O_DIRECTORY via NUL fd
 * so storage_sync_dir() in upstream/src/slot.c works on Windows. */
#include <stdarg.h>
static inline int pldmgr_win_open(const char *path, int flags, ...) {
    if (flags & O_DIRECTORY) {
        struct stat st;
        if (stat(path, &st) != 0) return -1;
        if (!S_ISDIR(st.st_mode)) {
            errno = ENOTDIR;
            return -1;
        }
        return _open("NUL", _O_RDONLY);
    }
    int mode = 0;
    if (flags & _O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = va_arg(ap, int);
        va_end(ap);
        return _open(path, flags | _O_BINARY, mode);
    }
    return _open(path, flags | _O_BINARY);
}
#define open pldmgr_win_open

/* POSIX time helpers missing in MinGW UCRT */
#ifndef gmtime_r
static inline struct tm *pldmgr_win_gmtime_r(const time_t *timep, struct tm *result) {
    return (gmtime_s(result, timep) == 0) ? result : NULL;
}
#define gmtime_r(t, r) pldmgr_win_gmtime_r((t), (r))
#endif

#ifndef localtime_r
static inline struct tm *pldmgr_win_localtime_r(const time_t *timep, struct tm *result) {
    return (localtime_s(result, timep) == 0) ? result : NULL;
}
#define localtime_r(t, r) pldmgr_win_localtime_r((t), (r))
#endif

#ifndef timegm
#define timegm(tm_ptr) _mkgmtime((tm_ptr))
#endif

/* POSIX *at() shims for Windows (used by sources_clear_cache and self-update) */
#ifndef AT_FDCWD
#define AT_FDCWD (-100)
#endif

static inline int pldmgr_win_dirfd(DIR *d) {
    (void)d;
    return AT_FDCWD;
}
#define dirfd(d) pldmgr_win_dirfd((d))

static inline int pldmgr_win_unlinkat(int dfd, const char *pathname, int flags) {
    (void)dfd;
    (void)flags;
    return _unlink(pathname);
}
#define unlinkat(dfd, path, flags) pldmgr_win_unlinkat((dfd), (path), (flags))

static inline int pldmgr_win_renameat(int olddirfd, const char *oldpath,
                                      int newdirfd, const char *newpath) {
    (void)olddirfd;
    (void)newdirfd;
    return pldmgr_win_rename(oldpath, newpath);
}
#define renameat(od, op, nd, np) pldmgr_win_renameat((od), (op), (nd), (np))

static inline DIR *pldmgr_win_fdopendir(int fd) {
    (void)fd;
    errno = ENOSYS;
    return NULL;
}
#define fdopendir(fd) pldmgr_win_fdopendir((fd))

#endif /* _WIN32 */

#endif /* PLDMGR_WIN_COMPAT_H */
