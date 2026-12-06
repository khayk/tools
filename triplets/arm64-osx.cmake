set(VCPKG_TARGET_ARCHITECTURE arm64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)

set(VCPKG_CMAKE_SYSTEM_NAME Darwin)
set(VCPKG_OSX_ARCHITECTURES arm64)

# Overlay of vcpkg's builtin triplet (copied above). gtest's build only asks for
# C++17, so it compiles with the compiler's default standard. Where that is
# below C++20 (GCC <= 15, Clang, MSVC), the char8_t printers are left out
# of the gtest library while our C++23 code still sees them in the headers, and
# linking fails. Build gtest with the project's standard.
if(PORT STREQUAL "gtest")
    list(APPEND VCPKG_CMAKE_CONFIGURE_OPTIONS "-DCMAKE_CXX_STANDARD=23")
endif()
