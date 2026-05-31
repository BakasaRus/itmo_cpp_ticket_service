cmake_minimum_required(VERSION 3.20)
project(itmo_ticket LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 11)
    message(FATAL_ERROR "GCC >= 11 required, got ${CMAKE_CXX_COMPILER_VERSION}")
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 14)
    message(FATAL_ERROR "Clang >= 14 required, got ${CMAKE_CXX_COMPILER_VERSION}")
endif()

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

add_library(itmo_ticket_warnings INTERFACE)
target_compile_options(itmo_ticket_warnings INTERFACE
    -Wall -Wextra -Wpedantic
)

option(ITMO_TICKET_TSAN "Build with ThreadSanitizer" OFF)
if(ITMO_TICKET_TSAN)
    message(STATUS "ThreadSanitizer enabled")
    add_compile_options(-fsanitize=thread -g -O1 -fno-omit-frame-pointer)
    add_link_options(-fsanitize=thread)
endif()

include(FetchContent)
set(FETCHCONTENT_QUIET OFF)

FetchContent_Declare(
    httplib
    GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
    GIT_TAG        v0.15.3
)
FetchContent_MakeAvailable(httplib)

FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG        v3.11.3
)
FetchContent_MakeAvailable(nlohmann_json)

FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG        v1.14.0
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

FetchContent_Declare(
    benchmark
    GIT_REPOSITORY https://github.com/google/benchmark.git
    GIT_TAG        v1.8.3
)
set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(benchmark)

add_library(ticket_lib STATIC
    src/event.cpp
    src/reservation.cpp
    src/ticket_service.cpp
)
target_include_directories(ticket_lib PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(ticket_lib PUBLIC itmo_ticket_warnings)

add_executable(ticket_service app/main.cpp)
target_link_libraries(ticket_service
    PRIVATE ticket_lib
            httplib::httplib
            nlohmann_json::nlohmann_json
            itmo_ticket_warnings
)

enable_testing()
add_executable(ticket_tests
    tests/test_ticket_service.cpp
)
target_link_libraries(ticket_tests
    PRIVATE ticket_lib
            GTest::gtest_main
            itmo_ticket_warnings
)
include(GoogleTest)
gtest_discover_tests(ticket_tests)

add_executable(ticket_bench bench/bench_ticket_service.cpp)
target_link_libraries(ticket_bench
    PRIVATE ticket_lib
            benchmark::benchmark
            benchmark::benchmark_main
            nlohmann_json::nlohmann_json
            itmo_ticket_warnings
)
target_compile_definitions(ticket_bench PRIVATE
    ITMO_TICKET_DEFAULT_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data/events.jsonl"
    ITMO_TICKET_DEFAULT_META="${CMAKE_CURRENT_SOURCE_DIR}/data/meta.json"
)
