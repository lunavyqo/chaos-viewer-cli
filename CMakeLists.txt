cmake_minimum_required(VERSION 3.25)

project(lagoon VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(FetchContent)
include(CTest)

if(POLICY CMP0169)
    cmake_policy(SET CMP0169 OLD)
endif()

set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install OFF CACHE BOOL "" FORCE)
set(CLI11_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(CLI11_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(FMT_TEST OFF CACHE BOOL "" FORCE)
set(FMT_DOC OFF CACHE BOOL "" FORCE)
set(FMT_INSTALL OFF CACHE BOOL "" FORCE)
set(DOCTEST_WITH_TESTS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.12.0
    GIT_SHALLOW TRUE
    SYSTEM)
FetchContent_Declare(
    cli11
    GIT_REPOSITORY https://github.com/CLIUtils/CLI11.git
    GIT_TAG v2.7.2
    GIT_SHALLOW TRUE
    SYSTEM)
FetchContent_Declare(
    fmt
    GIT_REPOSITORY https://github.com/fmtlib/fmt.git
    GIT_TAG 12.2.1
    GIT_SHALLOW TRUE
    SYSTEM)
FetchContent_Declare(
    doctest
    GIT_REPOSITORY https://github.com/doctest/doctest.git
    GIT_TAG v2.5.3
    GIT_SHALLOW TRUE
    SYSTEM)
FetchContent_Declare(
    tomlplusplus
    GIT_REPOSITORY https://github.com/marzer/tomlplusplus.git
    GIT_TAG v3.4.0
    GIT_SHALLOW TRUE
    SYSTEM)

FetchContent_MakeAvailable(nlohmann_json cli11 fmt tomlplusplus)
if(BUILD_TESTING)
    FetchContent_MakeAvailable(doctest)
endif()

add_library(chaos_warnings INTERFACE)
if(MSVC)
    target_compile_options(chaos_warnings INTERFACE /W4 /WX /permissive-)
else()
    target_compile_options(chaos_warnings INTERFACE
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wsign-conversion
        -Wshadow
        -Wnon-virtual-dtor
        -Wold-style-cast
        -Woverloaded-virtual
        -Werror)
endif()

add_library(chaos_core STATIC
    src/util.cpp
    src/schema.cpp
    src/generate.cpp
    src/http.cpp
    src/discover.cpp
    src/load.cpp
    src/conventions.cpp
    src/projects.cpp
    src/prioritize.cpp
    src/attempts.cpp
    src/claims.cpp
    src/langmode.cpp
    src/prompt.cpp
    src/prompt_text.cpp
    src/cpp_migrate.cpp
    src/templates.cpp
    src/tools.cpp
    src/launch.cpp
    src/clipboard.cpp
    src/modules.cpp
    src/tui.cpp)
target_include_directories(chaos_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_definitions(chaos_core PUBLIC LAGOON_VERSION="0.1.0")
target_link_libraries(chaos_core
    PUBLIC fmt::fmt
    PRIVATE nlohmann_json::nlohmann_json tomlplusplus::tomlplusplus chaos_warnings)

if(WIN32)
    target_link_libraries(chaos_core PUBLIC winhttp)
else()
    find_package(CURL REQUIRED)
    target_link_libraries(chaos_core PUBLIC CURL::libcurl)
endif()

add_executable(lagoon src/cli/main.cpp)
target_link_libraries(lagoon PRIVATE chaos_core CLI11::CLI11 fmt::fmt chaos_warnings)
if(WIN32)
    target_link_options(lagoon PRIVATE -static)
endif()

if(BUILD_TESTING)
    add_executable(chaos_tests
        tests/test_main.cpp
        tests/test_core.cpp
        tests/test_prompt.cpp
        tests/test_launch.cpp)
    target_include_directories(chaos_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_link_libraries(chaos_tests PRIVATE chaos_core doctest::doctest nlohmann_json::nlohmann_json chaos_warnings)
    include("${doctest_SOURCE_DIR}/scripts/cmake/doctest.cmake")
    doctest_discover_tests(chaos_tests)
endif()
