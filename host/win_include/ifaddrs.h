#pragma once
/* Minimal POSIX <ifaddrs.h> stub for Windows builds (used only by upstream/src/utils.c) */
#include <winsock2.h>
#include <ws2tcpip.h>

struct ifaddrs {
    struct ifaddrs *ifa_next;
    char *ifa_name;
    unsigned int ifa_flags;
    struct sockaddr *ifa_addr;
};

static inline int getifaddrs(struct ifaddrs **ifap) {
    if (ifap) *ifap = NULL;
    return -1;
}

static inline void freeifaddrs(struct ifaddrs *ifa) {
    (void)ifa;
}
