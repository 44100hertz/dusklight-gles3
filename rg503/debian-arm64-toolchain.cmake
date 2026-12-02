# Run in Debian trixie (amd64) with the aarch64 GNU cross compiler and arm64
# development packages installed via dpkg multiarch. Do not use an x86 SDL.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_C_COMPILER aarch64-linux-gnu-gcc)
set(CMAKE_CXX_COMPILER aarch64-linux-gnu-g++)
set(CMAKE_LIBRARY_ARCHITECTURE aarch64-linux-gnu)
set(CMAKE_FIND_ROOT_PATH /usr/aarch64-linux-gnu /usr)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
# /usr is a multiarch root; do not pick host package configs from it.
set(CMAKE_IGNORE_PATH "/usr/lib/x86_64-linux-gnu;/usr/local/lib/x86_64-linux-gnu")
set(ENV{PKG_CONFIG_LIBDIR} "/usr/lib/aarch64-linux-gnu/pkgconfig:/usr/share/pkgconfig")
set(ENV{PKG_CONFIG_PATH} "")
set(SDL3_DIR "/usr/lib/aarch64-linux-gnu/cmake/SDL3" CACHE PATH "Target SDL3 package")
set(OPENSSL_ROOT_DIR "/usr" CACHE PATH "Debian multiarch OpenSSL root")
