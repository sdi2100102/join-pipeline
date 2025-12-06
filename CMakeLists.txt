# CMakeList.txt

########################################################
# Configuration & dependencies
########################################################

cmake_minimum_required(VERSION 3.16)

project(SigmodContest)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

Include(FetchContent)

FetchContent_Declare(
    Catch2
    URL https://github.com/catchorg/Catch2/archive/refs/tags/v3.8.0.tar.gz
)

FetchContent_MakeAvailable(Catch2)

FetchContent_Declare(
    abseil
    URL https://github.com/abseil/abseil-cpp/releases/download/20240722.1/abseil-cpp-20240722.1.tar.gz
)

set(ABSL_PROPAGATE_CXX_STD ON)
set(ABSL_ENABLE_INSTALL ON)
FetchContent_MakeAvailable(abseil)

FetchContent_Declare(
    re2
    URL https://github.com/google/re2/releases/download/2024-07-02/re2-2024-07-02.tar.gz
)

FetchContent_MakeAvailable(re2)

FetchContent_Declare(
    json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
)

FetchContent_MakeAvailable(json)

FetchContent_Declare(
    sql-parser
    URL https://github.com/a858438680/sql-parser/archive/refs/tags/win-port-2.tar.gz
)
set(HSQL_ENABLE_WERROR OFF)
FetchContent_MakeAvailable(sql-parser)

FetchContent_Declare(
    range-v3
    URL https://github.com/ericniebler/range-v3/archive/refs/tags/0.12.0.tar.gz
)

FetchContent_MakeAvailable(range-v3)

FetchContent_Declare(
    fmtlib
    URL https://github.com/fmtlib/fmt/releases/download/11.1.3/fmt-11.1.3.zip
)

FetchContent_MakeAvailable(fmtlib)

FetchContent_Declare(
    duckdb
    URL https://github.com/duckdb/duckdb/archive/refs/tags/v1.2.1.tar.gz
)
set(ENABLE_SANITIZER OFF)
set(ENABLE_UBSAN OFF)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "ppc|powerpc|ppc64|ppc64le")
    message("Disabling jemalloc extension of DuckDB on Power.")
    set(SKIP_EXTENSIONS jemalloc)
endif()
FetchContent_MakeAvailable(duckdb)

# Include all sources from /src directory. CONFIGURE_DEPENDS can be unreliable.
# Try re-running cmake in case changes are not recognized.
file(GLOB SIGMODPC_SRC
    CONFIGURE_DEPENDS
    "src/*.cpp"
)

# Enable server-specific compiler optimizations.
# Use march=native for all but Power servers, which results in the following error:
#    clang++-18: error: unsupported option '-march=' for target 'powerpc64le-unknown-linux-gnu'
# This flag works on other Power systems, but for now, we disable march=native on all Power machines.
if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "ppc|powerpc|ppc64|ppc64le")
    add_compile_options(-march=native)
endif()

########################################################
# Targets
########################################################

add_executable(run ${SIGMODPC_SRC} tests/read_sql.cpp)
add_executable(unit_tests ${SIGMODPC_SRC} tests/unit_tests.cpp)
# run variants for different hash implementations
add_executable(run_robin ${SIGMODPC_SRC} tests/read_sql.cpp)
add_executable(run_hopscotch ${SIGMODPC_SRC} tests/read_sql.cpp)
add_executable(run_cuckoo ${SIGMODPC_SRC} tests/read_sql.cpp)
add_executable(run_stl ${SIGMODPC_SRC} tests/read_sql.cpp)
# unit test variants for different hash implementations
add_executable(unit_tests_stl ${SIGMODPC_SRC} tests/unit_tests.cpp)
add_executable(unit_tests_robin ${SIGMODPC_SRC} tests/unit_tests.cpp)
add_executable(unit_tests_hopscotch ${SIGMODPC_SRC} tests/unit_tests.cpp)
add_executable(unit_tests_cuckoo ${SIGMODPC_SRC} tests/unit_tests.cpp)

# unit_tests_hash variants (compile unit_tests_hash.cpp with each hash variant)
add_executable(unit_tests_hash_stl ${SIGMODPC_SRC} tests/unit_tests_hash.cpp tests/unit_tests_hash_db.cpp)
add_executable(unit_tests_hash_robin ${SIGMODPC_SRC} tests/unit_tests_hash.cpp tests/unit_tests_hash_db.cpp)
add_executable(unit_tests_hash_hopscotch ${SIGMODPC_SRC} tests/unit_tests_hash.cpp tests/unit_tests_hash_db.cpp)
add_executable(unit_tests_hash_cuckoo ${SIGMODPC_SRC} tests/unit_tests_hash.cpp tests/unit_tests_hash_db.cpp)
add_executable(build_database tests/build_database.cpp)

# Add bench executable and a set of hash-variant bench targets (mirror run variants)
add_executable(bench ${SIGMODPC_SRC} tests/bench.cpp)
add_executable(bench_robin ${SIGMODPC_SRC} tests/bench.cpp)
add_executable(bench_hopscotch ${SIGMODPC_SRC} tests/bench.cpp)
add_executable(bench_cuckoo ${SIGMODPC_SRC} tests/bench.cpp)
add_executable(bench_stl ${SIGMODPC_SRC} tests/bench.cpp)

# new: test_columnar executable using STL hash map
add_executable(test_columnar ${SIGMODPC_SRC} tests/test_columnar.cpp)

# new: test_join_p1 executable using STL hash map (testing join operation with example impl, and part 1 value_t impl)
add_executable(test_join_p1 ${SIGMODPC_SRC} tests/test_join_p1.cpp)

# For all executables
if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    target_compile_definitions(run PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_definitions(build_database PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_definitions(unit_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
    # keep behavior consistent on Windows for bench as well
    target_compile_definitions(bench PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_definitions(bench_robin PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_definitions(bench_hopscotch PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_definitions(bench_cuckoo PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_definitions(bench_stl PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Windows")
    add_executable(build_cache ${SIGMODPC_SRC} tests/read_sql.cpp)
    add_executable(fast ${SIGMODPC_SRC} tests/read_sql.cpp)

    # new fast variants for different hash implementations
    add_executable(fast_robin ${SIGMODPC_SRC} tests/read_sql.cpp)
    add_executable(fast_hopscotch ${SIGMODPC_SRC} tests/read_sql.cpp)
    add_executable(fast_cuckoo ${SIGMODPC_SRC} tests/read_sql.cpp)
    add_executable(fast_stl ${SIGMODPC_SRC} tests/read_sql.cpp)

    target_link_libraries(build_cache PRIVATE re2 fmt range-v3 nlohmann_json::nlohmann_json sqlparser duckdb)
    target_compile_definitions(build_cache PRIVATE TEAMOPT_USE_DUCKDB TEAMOPT_BUILD_CACHE)

    target_link_libraries(fast PRIVATE re2 fmt range-v3 nlohmann_json::nlohmann_json sqlparser)
    target_link_libraries(fast_robin PRIVATE re2 fmt range-v3 nlohmann_json::nlohmann_json sqlparser)
    target_link_libraries(fast_hopscotch PRIVATE re2 fmt range-v3 nlohmann_json::nlohmann_json sqlparser)
    target_link_libraries(fast_cuckoo PRIVATE re2 fmt range-v3 nlohmann_json::nlohmann_json sqlparser)
    target_link_libraries(fast_stl PRIVATE re2 fmt range-v3 nlohmann_json::nlohmann_json sqlparser)

    target_compile_definitions(fast_robin PRIVATE USE_ROBIN)
    target_compile_definitions(fast_hopscotch PRIVATE USE_HOPSCOTCH)
    target_compile_definitions(fast_cuckoo PRIVATE USE_CUCKOO)
    # fast_stl: no extra definition

    target_include_directories(build_cache PRIVATE include)
    target_include_directories(fast PRIVATE include)
    target_include_directories(fast_robin PRIVATE include)
    target_include_directories(fast_hopscotch PRIVATE include)
    target_include_directories(fast_cuckoo PRIVATE include)
    target_include_directories(fast_stl PRIVATE include)
endif()

target_link_libraries(run PRIVATE re2 fmt range-v3 nlohmann_json::nlohmann_json sqlparser duckdb)
target_compile_definitions(run PRIVATE TEAMOPT_USE_DUCKDB)

# bench linking/compile defs (mirror run)
target_link_libraries(bench PRIVATE re2 fmt range-v3 nlohmann_json::nlohmann_json sqlparser duckdb)
target_compile_definitions(bench PRIVATE TEAMOPT_USE_DUCKDB)

# Add this so unit_tests can find Catch2/fmt/etc
target_link_libraries(unit_tests PRIVATE re2 range-v3 fmt Catch2::Catch2WithMain)

########################################################
# Executable hash variants configuration
########################################################

# Variants for different hash implementations used in src/execute.cpp
target_link_libraries(run_robin PRIVATE re2 fmt range-v3 nlohmann_json::nlohmann_json sqlparser duckdb)
target_compile_definitions(run_robin PRIVATE TEAMOPT_USE_DUCKDB USE_ROBIN)
target_include_directories(run_robin PRIVATE include)

target_link_libraries(run_hopscotch PRIVATE re2 fmt range-v3 nlohmann_json::nlohmann_json sqlparser duckdb)
target_compile_definitions(run_hopscotch PRIVATE TEAMOPT_USE_DUCKDB USE_HOPSCOTCH)
target_include_directories(run_hopscotch PRIVATE include)

target_link_libraries(run_cuckoo PRIVATE re2 fmt range-v3 nlohmann_json::nlohmann_json sqlparser duckdb)
target_compile_definitions(run_cuckoo PRIVATE TEAMOPT_USE_DUCKDB USE_CUCKOO)
target_include_directories(run_cuckoo PRIVATE include)

target_link_libraries(run_stl PRIVATE re2 fmt range-v3 nlohmann_json::nlohmann_json sqlparser duckdb)
target_compile_definitions(run_stl PRIVATE TEAMOPT_USE_DUCKDB)
target_include_directories(run_stl PRIVATE include)

# bench variants: mirror run variants (link, defs, includes)
target_link_libraries(bench_robin PRIVATE re2 fmt range-v3 nlohmann_json::nlohmann_json sqlparser duckdb)
target_compile_definitions(bench_robin PRIVATE TEAMOPT_USE_DUCKDB USE_ROBIN)
target_include_directories(bench_robin PRIVATE include)

target_link_libraries(bench_hopscotch PRIVATE re2 fmt range-v3 nlohmann_json::nlohmann_json sqlparser duckdb)
target_compile_definitions(bench_hopscotch PRIVATE TEAMOPT_USE_DUCKDB USE_HOPSCOTCH)
target_include_directories(bench_hopscotch PRIVATE include)

target_link_libraries(bench_cuckoo PRIVATE re2 fmt range-v3 nlohmann_json::nlohmann_json sqlparser duckdb)
target_compile_definitions(bench_cuckoo PRIVATE TEAMOPT_USE_DUCKDB USE_CUCKOO)
target_include_directories(bench_cuckoo PRIVATE include)

target_link_libraries(bench_stl PRIVATE re2 fmt range-v3 nlohmann_json::nlohmann_json sqlparser duckdb)
target_compile_definitions(bench_stl PRIVATE TEAMOPT_USE_DUCKDB)
target_include_directories(bench_stl PRIVATE include)

########################################################
# Target output directories
########################################################

# Place selected executables in build/bin
set_target_properties(run_cuckoo run_hopscotch run_robin run_stl fast_robin fast_hopscotch fast_cuckoo fast_stl
                      unit_tests_stl unit_tests_robin unit_tests_hopscotch unit_tests_cuckoo
                      unit_tests_hash_stl unit_tests_hash_robin unit_tests_hash_hopscotch unit_tests_hash_cuckoo PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${CMAKE_BINARY_DIR}/bin"
)

# add bench targets to the same output directory group
set_target_properties(bench bench_robin bench_hopscotch bench_cuckoo bench_stl PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${CMAKE_BINARY_DIR}/bin"
)

# new: add test_columnar to output directory group
set_target_properties(test_columnar PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${CMAKE_BINARY_DIR}/bin"
)

# new: add test_join_pi to output directory group
set_target_properties(test_join_p1 PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${CMAKE_BINARY_DIR}/bin"
)

target_link_libraries(build_database PRIVATE fmt duckdb)
target_link_libraries(unit_tests_stl PRIVATE re2 range-v3 fmt Catch2::Catch2WithMain)
target_link_libraries(unit_tests_robin PRIVATE re2 range-v3 fmt Catch2::Catch2WithMain)
target_link_libraries(unit_tests_hopscotch PRIVATE re2 range-v3 fmt Catch2::Catch2WithMain)
target_link_libraries(unit_tests_cuckoo PRIVATE re2 range-v3 fmt Catch2::Catch2WithMain)

# link/hash variants for unit_tests_hash
target_link_libraries(unit_tests_hash_stl PRIVATE re2 range-v3 fmt Catch2::Catch2WithMain)
target_link_libraries(unit_tests_hash_robin PRIVATE re2 range-v3 fmt Catch2::Catch2WithMain)
target_link_libraries(unit_tests_hash_hopscotch PRIVATE re2 range-v3 fmt Catch2::Catch2WithMain)
target_link_libraries(unit_tests_hash_cuckoo PRIVATE re2 range-v3 fmt Catch2::Catch2WithMain)

target_compile_definitions(unit_tests_robin PRIVATE USE_ROBIN)
target_compile_definitions(unit_tests_hopscotch PRIVATE USE_HOPSCOTCH)
target_compile_definitions(unit_tests_cuckoo PRIVATE USE_CUCKOO)

# compile defs for hash-only unit tests
target_compile_definitions(unit_tests_hash_robin PRIVATE USE_ROBIN)
target_compile_definitions(unit_tests_hash_hopscotch PRIVATE USE_HOPSCOTCH)
target_compile_definitions(unit_tests_hash_cuckoo PRIVATE USE_CUCKOO)

target_include_directories(unit_tests_stl PRIVATE include)
target_include_directories(unit_tests_robin PRIVATE include)
target_include_directories(unit_tests_hopscotch PRIVATE include)
target_include_directories(unit_tests_cuckoo PRIVATE include)

# include for hash tests
target_include_directories(unit_tests_hash_stl PRIVATE include)
target_include_directories(unit_tests_hash_robin PRIVATE include)
target_include_directories(unit_tests_hash_hopscotch PRIVATE include)
target_include_directories(unit_tests_hash_cuckoo PRIVATE include)

target_include_directories(run PRIVATE include)
target_include_directories(build_database PRIVATE include)
target_include_directories(unit_tests PRIVATE include)

# include for bench targets
target_include_directories(bench PRIVATE include)
target_include_directories(bench_robin PRIVATE include)
target_include_directories(bench_hopscotch PRIVATE include)
target_include_directories(bench_cuckoo PRIVATE include)
target_include_directories(bench_stl PRIVATE include)

# new: wiring for test_columnar
target_link_libraries(test_columnar PRIVATE re2 range-v3 fmt Catch2::Catch2WithMain)
# test_columnar uses STL/hash test harness like unit_tests_stl (no DuckDB/json/sqlparser links)
target_include_directories(test_columnar PRIVATE include)

# new: wiring for test_join_p1
target_link_libraries(test_join_p1 PRIVATE re2 range-v3 fmt Catch2::Catch2WithMain)
target_include_directories(test_join_p1 PRIVATE include)


