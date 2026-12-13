cmake_minimum_required(VERSION 3.20)
project(ForgeCC VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

option(FORGE_BUILD_TESTS "Build unit and end-to-end tests" ON)
option(FORGE_WERROR "Treat compiler warnings as errors" ON)
set(FORGE_SANITIZE "" CACHE STRING "Sanitizers to enable, e.g. address,undefined")

add_library(forge_options INTERFACE)
target_compile_options(forge_options INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)
if(FORGE_WERROR)
    target_compile_options(forge_options INTERFACE -Werror)
endif()
if(FORGE_SANITIZE)
    target_compile_options(forge_options INTERFACE -fsanitize=${FORGE_SANITIZE} -fno-omit-frame-pointer -fno-sanitize-recover=all)
    target_link_options(forge_options INTERFACE -fsanitize=${FORGE_SANITIZE})
endif()

add_subdirectory(src)

if(FORGE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
