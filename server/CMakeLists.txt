cmake_minimum_required(VERSION 3.18)
project(zhongnan_server LANGUAGES CXX)

find_package(SQLite3 REQUIRED)
find_package(Threads REQUIRED)
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)

option(ZHONGNAN_USE_PORTABLE_REACTOR "Use Boost.Asio even on Linux" OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ZHONGNAN_USE_PORTABLE_REACTOR)
    set(PLATFORM_SOURCE src/reactor.cpp)
elseif(WIN32 OR APPLE OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(PLATFORM_SOURCE src/reactor_portable.cpp)
    find_package(Boost 1.74 CONFIG QUIET)
    if(NOT Boost_FOUND)
        find_package(Boost 1.74 REQUIRED)
    endif()
else()
    message(FATAL_ERROR "Supported systems are Linux, Windows and macOS")
endif()

set(RPC_PREFIX "${ROOT}/.local/grpc/usr" CACHE PATH "Optional extracted Ubuntu gRPC toolchain")
option(ZHONGNAN_USE_BUNDLED_RPC "Use the extracted Ubuntu amd64 gRPC toolchain when present" ON)
set(BUNDLED_RPC FALSE)
if(ZHONGNAN_USE_BUNDLED_RPC AND CMAKE_SYSTEM_NAME STREQUAL "Linux"
        AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64)$"
        AND EXISTS "${RPC_PREFIX}/bin/grpc_cpp_plugin")
    set(BUNDLED_RPC TRUE)
endif()

set(PROTO "${ROOT}/proto/agent.proto")
set(GENERATED "${CMAKE_CURRENT_BINARY_DIR}/generated")
if(BUNDLED_RPC)
    set(DEFAULT_RPC_PYTHON "${ROOT}/build/rpc-python")
else()
    set(DEFAULT_RPC_PYTHON "${CMAKE_CURRENT_BINARY_DIR}/rpc-python")
endif()
set(ZHONGNAN_RPC_PYTHON_DIR "${DEFAULT_RPC_PYTHON}" CACHE PATH "Destination for generated Python gRPC modules")
set(CPP_SOURCES "${GENERATED}/agent.pb.cc" "${GENERATED}/agent.grpc.pb.cc")
set(CPP_HEADERS "${GENERATED}/agent.pb.h" "${GENERATED}/agent.grpc.pb.h")
set(PYTHON_OUTPUTS "${ZHONGNAN_RPC_PYTHON_DIR}/agent_pb2.py" "${ZHONGNAN_RPC_PYTHON_DIR}/agent_pb2_grpc.py")
set(TEST_ENV "ZHONGNAN_AGENT_TIMEOUT_MS=500")

if(BUNDLED_RPC)
    set(RPC_LIB "${RPC_PREFIX}/lib/x86_64-linux-gnu")
    set(RPC_ENV "${CMAKE_COMMAND}" -E env "LD_LIBRARY_PATH=${RPC_LIB}")
    set(PROTOC "${RPC_PREFIX}/bin/protoc")
    set(CPP_PLUGIN "${RPC_PREFIX}/bin/grpc_cpp_plugin")
    set(PYTHON_PROTOC ${RPC_ENV} "${PROTOC}"
        "--plugin=protoc-gen-grpc_python=${RPC_PREFIX}/bin/grpc_python_plugin")
    set(TEST_PYTHON_PATH "${ZHONGNAN_RPC_PYTHON_DIR}:${ROOT}/.local/grpc-wheel:${RPC_PREFIX}/lib/python3/dist-packages")
    list(APPEND TEST_ENV "LD_LIBRARY_PATH=${RPC_LIB}")
else()
    find_package(gRPC CONFIG QUIET)
    if(gRPC_FOUND)
        set(GRPC_LIBRARY gRPC::grpc++)
        set(CPP_PLUGIN "$<TARGET_FILE:gRPC::grpc_cpp_plugin>")
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(GRPC REQUIRED IMPORTED_TARGET grpc++)
        find_program(CPP_PLUGIN grpc_cpp_plugin REQUIRED)
        set(GRPC_LIBRARY PkgConfig::GRPC)
    else()
        message(FATAL_ERROR "Install the gRPC development package or set CMAKE_PREFIX_PATH to its prefix")
    endif()
    if(NOT TARGET protobuf::protoc)
        find_package(Protobuf CONFIG QUIET)
        if(NOT Protobuf_FOUND)
            find_package(Protobuf REQUIRED)
        endif()
    endif()
    set(PROTOC "$<TARGET_FILE:protobuf::protoc>")
    set(PYTHON_PROTOC "${Python3_EXECUTABLE}" -m grpc_tools.protoc)
    set(TEST_PYTHON_PATH "${ZHONGNAN_RPC_PYTHON_DIR}")
endif()

add_custom_command(
    OUTPUT ${CPP_SOURCES} ${CPP_HEADERS} ${PYTHON_OUTPUTS}
    COMMAND ${CMAKE_COMMAND} -E make_directory "${GENERATED}" "${ZHONGNAN_RPC_PYTHON_DIR}"
    COMMAND ${RPC_ENV} "${PROTOC}"
        "--proto_path=${ROOT}/proto" "--cpp_out=${GENERATED}" "--grpc_out=${GENERATED}"
        "--plugin=protoc-gen-grpc=${CPP_PLUGIN}" "${PROTO}"
    COMMAND ${PYTHON_PROTOC} "-I${ROOT}/proto" "--python_out=${ZHONGNAN_RPC_PYTHON_DIR}"
        "--grpc_python_out=${ZHONGNAN_RPC_PYTHON_DIR}" "${PROTO}"
    DEPENDS "${PROTO}"
    VERBATIM)

add_library(zhongnan_core STATIC
    src/byte_buffer.cpp src/db_connection.cpp src/reactor_core.cpp ${PLATFORM_SOURCE}
    src/world_config.cpp src/idempotency_store.cpp src/single_player_service.cpp
    src/multiplayer_world.cpp src/quest.cpp src/agent_client.cpp
    ${CPP_SOURCES} ${CPP_HEADERS} ${PYTHON_OUTPUTS})
target_compile_features(zhongnan_core PUBLIC cxx_std_17)
set_target_properties(zhongnan_core PROPERTIES CXX_EXTENSIONS OFF)
target_include_directories(zhongnan_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_include_directories(zhongnan_core SYSTEM PUBLIC "${GENERATED}")
if(TARGET SQLite3::SQLite3)
    target_link_libraries(zhongnan_core PRIVATE SQLite3::SQLite3)
else()
    target_link_libraries(zhongnan_core PRIVATE SQLite::SQLite3)
endif()
target_link_libraries(zhongnan_core PUBLIC Threads::Threads)

if(BUNDLED_RPC AND EXISTS "${ROOT}/.local/include/nlohmann/json.hpp")
    target_include_directories(zhongnan_core SYSTEM PUBLIC "${ROOT}/.local/include")
else()
    find_package(nlohmann_json 3.11 CONFIG REQUIRED)
    target_link_libraries(zhongnan_core PUBLIC nlohmann_json::nlohmann_json)
endif()

if(PLATFORM_SOURCE STREQUAL "src/reactor_portable.cpp")
    target_link_libraries(zhongnan_core PRIVATE Boost::headers)
    target_compile_definitions(zhongnan_core PRIVATE BOOST_ERROR_CODE_HEADER_ONLY)
endif()

if(BUNDLED_RPC)
    target_include_directories(zhongnan_core SYSTEM PUBLIC "${RPC_PREFIX}/include")
    target_link_options(zhongnan_core PUBLIC "LINKER:-rpath-link,${RPC_LIB}")
    target_link_libraries(zhongnan_core PUBLIC
        "${RPC_LIB}/libgrpc++.so" "${RPC_LIB}/libgrpc.so" "${RPC_LIB}/libgpr.so" "${RPC_LIB}/libprotobuf.so")
    # The extracted binaries use the non-ASan layout for gRPC mutexes.
    target_compile_definitions(zhongnan_core PUBLIC GRPC_ASAN_SUPPRESSED)
else()
    target_link_libraries(zhongnan_core PUBLIC ${GRPC_LIBRARY} protobuf::libprotobuf)
endif()

if(WIN32)
    target_compile_definitions(zhongnan_core PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)
    target_link_libraries(zhongnan_core PUBLIC bcrypt ws2_32 mswsock)
endif()
if(MSVC)
    target_compile_options(zhongnan_core PRIVATE /W4 /utf-8)
else()
    target_compile_options(zhongnan_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(zhongnan_server src/main.cpp)
target_link_libraries(zhongnan_server PRIVATE zhongnan_core)
set_target_properties(zhongnan_server PROPERTIES CXX_EXTENSIONS OFF)
if(WIN32 AND MINGW)
    target_link_options(zhongnan_server PRIVATE -municode)
    set(runtime_dirs ${CMAKE_PREFIX_PATH})
    list(TRANSFORM runtime_dirs APPEND "/bin")
    get_filename_component(compiler_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    add_custom_command(TARGET zhongnan_server POST_BUILD
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/stage-mingw-runtime.py"
                "$<TARGET_FILE:zhongnan_server>" "${CMAKE_OBJDUMP}" ${runtime_dirs} "${compiler_dir}"
        VERBATIM)
endif()
if(MSVC)
    target_compile_options(zhongnan_server PRIVATE /W4 /utf-8)
else()
    target_compile_options(zhongnan_server PRIVATE -Wall -Wextra -Wpedantic)
endif()

include(CTest)
if(BUILD_TESTING)
    find_package(GTest CONFIG QUIET)
    if(NOT GTest_FOUND)
        find_package(GTest QUIET)
    endif()

    function(zhongnan_add_unit_test target_name source_file)
        add_executable(${target_name} "${source_file}")
        target_link_libraries(${target_name} PRIVATE zhongnan_core)
        set_target_properties(${target_name} PROPERTIES CXX_EXTENSIONS OFF)
        if(GTest_FOUND)
            target_link_libraries(${target_name} PRIVATE GTest::gtest_main)
        else()
            target_include_directories(${target_name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
            target_compile_definitions(${target_name} PRIVATE ZHONGNAN_USE_GTEST_COMPAT)
        endif()
        if(MSVC)
            target_compile_options(${target_name} PRIVATE /W4 /utf-8)
        else()
            target_compile_options(${target_name} PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        add_test(NAME ${target_name} COMMAND ${target_name})
        if(BUNDLED_RPC)
            set_tests_properties(${target_name} PROPERTIES TIMEOUT 30 ENVIRONMENT "LD_LIBRARY_PATH=${RPC_LIB}")
        else()
            set_tests_properties(${target_name} PROPERTIES TIMEOUT 30)
        endif()
    endfunction()

    zhongnan_add_unit_test(byte_buffer_test tests/byte_buffer_test.cpp)
    zhongnan_add_unit_test(reactor_edge_test tests/reactor_edge_test.cpp)
    zhongnan_add_unit_test(sqlite_wal_test tests/sqlite_wal_test.cpp)
    zhongnan_add_unit_test(async_agent_test tests/async_agent_test.cpp)
    zhongnan_add_unit_test(world_engine_test tests/world_engine_test.cpp)
    target_compile_definitions(world_engine_test PRIVATE "ZHONGNAN_WORLD_CONFIG_PATH=\"${ROOT}/data/world_config.json\"")
    zhongnan_add_unit_test(observability_test tests/observability_test.cpp)

    add_test(NAME backend_smoke COMMAND "${Python3_EXECUTABLE}" -B
        "${ROOT}/scripts/backend-smoke.py" "$<TARGET_FILE:zhongnan_server>")
    add_test(NAME legacy_ping COMMAND "${Python3_EXECUTABLE}" -B
        "${ROOT}/scripts/smoke.py" "$<TARGET_FILE:zhongnan_server>")
    add_test(NAME model_adapter COMMAND "${CMAKE_COMMAND}" -E env "PYTHONPATH=${ROOT}/agent"
        "${Python3_EXECUTABLE}" -B -m unittest discover -s "${ROOT}/agent/tests" -p rpc_model_test.py)
    list(APPEND TEST_ENV "PYTHONPATH=${TEST_PYTHON_PATH}")
    set_tests_properties(backend_smoke legacy_ping PROPERTIES TIMEOUT 50 ENVIRONMENT "${TEST_ENV}")
endif()
