cmake_minimum_required(VERSION 3.16)
project(ps5-payload-manager-pc C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(Threads REQUIRED)

set(UPSTREAM_DIR "${CMAKE_CURRENT_SOURCE_DIR}/upstream")
set(GENERATED_ASSETS_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated_assets")

# 1. Generate embedded frontend + CA headers into the build directory (keeps upstream/ clean)
execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/build_assets.py"
            --upstream "${UPSTREAM_DIR}"
            --out-dir "${GENERATED_ASSETS_DIR}"
            --variant "PC"
    RESULT_VARIABLE ASSETS_RC
)
if(NOT ASSETS_RC EQUAL 0)
    message(FATAL_ERROR "Failed to build frontend / generate embedded asset headers.")
endif()

# Provide Mozilla CA bundle to CMake FetchContent (fixes WinLibs CMake with no default CAfile)
set(CMAKE_TLS_CAINFO "${GENERATED_ASSETS_DIR}/cacert.pem")

# 2. Locate libcurl and libmicrohttpd (use system/MSYS2/Homebrew packages first; fetch on Windows if missing)
find_package(PkgConfig QUIET)

if(PkgConfig_FOUND)
    pkg_check_modules(MHD IMPORTED_TARGET libmicrohttpd)
    pkg_check_modules(LIBCURL IMPORTED_TARGET libcurl)
endif()

if(NOT TARGET PkgConfig::LIBCURL)
    find_package(CURL QUIET)
    if(CURL_FOUND)
        set(PLDMGR_CURL_TARGET CURL::libcurl)
    elseif(WIN32)
        message(STATUS "System libcurl not found — fetching libcurl via FetchContent (Schannel TLS)...")
        include(FetchContent)
        set(BUILD_CURL_EXE OFF CACHE BOOL "" FORCE)
        set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
        set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
        set(CURL_USE_SCHANNEL ON CACHE BOOL "" FORCE)
        set(CURL_USE_LIBPSL OFF CACHE BOOL "" FORCE)
        set(CURL_USE_LIBSSH2 OFF CACHE BOOL "" FORCE)
        set(USE_LIBIDN2 OFF CACHE BOOL "" FORCE)
        set(USE_NGHTTP2 OFF CACHE BOOL "" FORCE)
        set(CURL_BROTLI OFF CACHE BOOL "" FORCE)
        set(CURL_ZSTD OFF CACHE BOOL "" FORCE)
        set(CURL_ZLIB OFF CACHE BOOL "" FORCE)
        set(HTTP_ONLY ON CACHE BOOL "" FORCE)
        set(CURL_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
        FetchContent_Declare(
            curl
            URL https://curl.se/download/curl-8.12.1.tar.xz
            TLS_CAINFO "${GENERATED_ASSETS_DIR}/cacert.pem"
            DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        )
        FetchContent_MakeAvailable(curl)
        set(PLDMGR_CURL_TARGET CURL::libcurl)
    else()
        message(FATAL_ERROR "libcurl development files not found. Install libcurl4-openssl-dev (Linux) or curl (macOS).")
    endif()
else()
    set(PLDMGR_CURL_TARGET PkgConfig::LIBCURL)
endif()

if(TARGET PkgConfig::MHD)
    set(PLDMGR_MHD_TARGET PkgConfig::MHD)
elseif(WIN32)
    message(STATUS "System libmicrohttpd not found — building libmicrohttpd 1.0.1 via FetchContent...")
    include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/microhttpd.cmake")
    set(PLDMGR_MHD_TARGET microhttpd)
else()
    message(FATAL_ERROR "libmicrohttpd development files not found. Install libmicrohttpd-dev (Linux) or libmicrohttpd (macOS).")
endif()

# 3. Portable upstream backend sources (zero edits to upstream/)
set(UPSTREAM_PORTABLE_SRCS
    "${UPSTREAM_DIR}/src/http_server.c"
    "${UPSTREAM_DIR}/src/config.c"
    "${UPSTREAM_DIR}/src/log_server.c"
    "${UPSTREAM_DIR}/src/sha256.c"
    "${UPSTREAM_DIR}/src/json_helpers.c"
    "${UPSTREAM_DIR}/src/repository.c"
    "${UPSTREAM_DIR}/src/sources.c"
    "${UPSTREAM_DIR}/src/payload_mgr.c"
    "${UPSTREAM_DIR}/src/history_mgr.c"
    "${UPSTREAM_DIR}/src/slot.c"
    "${UPSTREAM_DIR}/src/payload_api.c"
    "${UPSTREAM_DIR}/src/payload_api_errors.c"
    "${UPSTREAM_DIR}/src/update_rules.c"
    "${UPSTREAM_DIR}/src/utils.c"
)

# 4. PC host replacement layer
set(HOST_SRCS
    "${CMAKE_CURRENT_SOURCE_DIR}/host/main_pc.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/ps5_stubs.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/host/self_update_pc.c"
)

# Allow host/include/sources.h and host/include/slot.h to intercept self-update
# calls cleanly on PC builds without touching upstream/.
set_source_files_properties("${UPSTREAM_DIR}/src/sources.c"
    PROPERTIES COMPILE_DEFINITIONS "PLDMGR_COMPILING_UPSTREAM_SOURCES=1"
)
set_source_files_properties("${UPSTREAM_DIR}/src/slot.c"
    PROPERTIES COMPILE_DEFINITIONS "PLDMGR_COMPILING_UPSTREAM_SLOT=1"
)

add_executable(pldmgr-pc ${UPSTREAM_PORTABLE_SRCS} ${HOST_SRCS})

# Order matters: host/include MUST precede upstream/include so #include_next works!
target_include_directories(pldmgr-pc PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/host/include"
    "${GENERATED_ASSETS_DIR}"
    "${UPSTREAM_DIR}/include"
)

# Redirect all /data/pldmgr paths to "." (main_pc.c chdir()s into --data-dir on startup)
target_compile_definitions(pldmgr-pc PRIVATE
    PLDMGR_PC_BUILD=1
    PLDMGR_DATA_DIR_STR="."
    PLDMGR_USB_ROOT_FORMAT="./usb%d"
    _DEFAULT_SOURCE
)

if(WIN32)
    target_include_directories(pldmgr-pc PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/host/win_include"
    )
    target_compile_options(pldmgr-pc PRIVATE
        -include "${CMAKE_CURRENT_SOURCE_DIR}/host/win_compat.h"
    )
    target_link_libraries(pldmgr-pc PRIVATE ws2_32 shell32 crypt32 bcrypt)
endif()

target_link_libraries(pldmgr-pc PRIVATE
    ${PLDMGR_MHD_TARGET}
    ${PLDMGR_CURL_TARGET}
    Threads::Threads
)
