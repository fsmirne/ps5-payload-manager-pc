# Fallback CMake builder for GNU libmicrohttpd 1.0.1 on Windows (MinGW-w64)
# Used automatically when pkg-config does not find a preinstalled libmicrohttpd.

include(FetchContent)

FetchContent_Declare(
    libmicrohttpd
    URL https://ftp.gnu.org/gnu/libmicrohttpd/libmicrohttpd-1.0.1.tar.gz
    URL_HASH SHA256=a89e09fc9b4de34dde19f4fcb4faaa1ce10299b9908db1132bbfa1de47882b94
    TLS_CAINFO "${CMAKE_TLS_CAINFO}"
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(libmicrohttpd)

set(MHD_SRC_DIR "${libmicrohttpd_SOURCE_DIR}/src/microhttpd")
set(MHD_INC_DIR "${libmicrohttpd_SOURCE_DIR}/src/include")
set(MHD_CFG_DIR "${CMAKE_BINARY_DIR}/mhd_config")
file(MAKE_DIRECTORY "${MHD_CFG_DIR}")

# Minimal MHD_config.h tailored for MinGW-w64 (UCRT)
file(WRITE "${MHD_CFG_DIR}/MHD_config.h" "
#pragma once
#define PACKAGE \"libmicrohttpd\"
#define PACKAGE_NAME \"GNU Libmicrohttpd\"
#define PACKAGE_VERSION \"1.0.1\"
#define WINDOWS 1
#define _WIN32_WINNT 0x0601
#define INLINE_FUNC 1
#define _MHD_static_inline static inline
#define _MHD_NORETURN _Noreturn
#define _MHD_ITC_SOCKETPAIR 1
#define MHD_W32_SOCKETS 1
#define MHD_USE_W32_THREADS 1
#define SIZEOF_SIZE_T 8
#define SIZEOF_STRUCT_TIMEVAL_TV_SEC 4
#define SIZEOF_INT64_T 8
#define SIZEOF_UINT64_T 8
#define SIZEOF_INT 4
#define SIZEOF_UNSIGNED_INT 4
#define SIZEOF_UNSIGNED_LONG_LONG 8
#define HAVE_STDINT_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1
#define HAVE_STRINGS_H 1
#define HAVE_STDDEF_H 1
#define HAVE_STDBOOL_H 1
#define HAVE_LIMITS_H 1
#define HAVE_ERRNO_H 1
#define HAVE_FCNTL_H 1
#define HAVE_TIME_H 1
#define HAVE_SYS_STAT_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_WINSOCK2_H 1
#define HAVE_WS2TCPIP_H 1
#define HAVE_WINDOWS_H 1
#define HAVE_UNISTD_H 1
#define HAVE_GETTIMEOFDAY 1
#define HAVE_CLOCK_GETTIME 1
#define HAVE_NANOSLEEP 1
#define HAVE_INET6 1
#define HAVE_POSTPROCESSOR 1
#define HAVE_MESSAGES 1
#define HAVE_LISTEN_SHUTDOWN 1
#define HAVE_POLL 1
#define HAVE_DECL_TCP_NODELAY 1
#define HAVE_DECL_IPPROTO_TCP 1
#define HAVE_DECL_SOL_SOCKET 1
#define HAVE_DECL_SO_REUSEADDR 1
#define _MHD_SOCKLEN_T socklen_t
#define _MHD_EXTERN
#define MHD_STATIC_BUILD 1
")

set(MHD_SOURCES
    "${MHD_SRC_DIR}/connection.c"
    "${MHD_SRC_DIR}/daemon.c"
    "${MHD_SRC_DIR}/internal.c"
    "${MHD_SRC_DIR}/memorypool.c"
    "${MHD_SRC_DIR}/mhd_compat.c"
    "${MHD_SRC_DIR}/mhd_itc.c"
    "${MHD_SRC_DIR}/mhd_mono_clock.c"
    "${MHD_SRC_DIR}/mhd_panic.c"
    "${MHD_SRC_DIR}/mhd_send.c"
    "${MHD_SRC_DIR}/mhd_sockets.c"
    "${MHD_SRC_DIR}/mhd_str.c"
    "${MHD_SRC_DIR}/mhd_threads.c"
    "${MHD_SRC_DIR}/postprocessor.c"
    "${MHD_SRC_DIR}/reason_phrase.c"
    "${MHD_SRC_DIR}/response.c"
    "${MHD_SRC_DIR}/sysfdsetsize.c"
    "${MHD_SRC_DIR}/tsearch.c"
)

add_library(microhttpd STATIC ${MHD_SOURCES})
target_include_directories(microhttpd PUBLIC
    "${MHD_INC_DIR}"
    "${MHD_CFG_DIR}"
    "${MHD_SRC_DIR}"
)
target_compile_definitions(microhttpd PRIVATE
    BUILDING_MHD_LIB=1
    MHD_STATIC_BUILD=1
    _WIN32_WINNT=0x0601
)
target_link_libraries(microhttpd PUBLIC ws2_32)
