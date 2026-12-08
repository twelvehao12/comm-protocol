cmake_minimum_required(VERSION 3.20)
project(comm_protocol VERSION 1.0.0 LANGUAGES CXX)

if(POLICY CMP0167)
    cmake_policy(SET CMP0167 NEW)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(PROTO_BUILD_TOML "Build TOML configuration adapter" ON)
option(PROTO_BUILD_JSON "Build JSON configuration adapter" ON)
option(PROTO_BUILD_APP "Build standalone protoctl CLI" ON)
option(PROTO_BUILD_TESTS "Build unit/integration tests" ON)
option(PROTO_BUILD_EXAMPLES "Build C++ integration example" ON)
option(PROTO_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

add_library(commcodec
    src/codec/byte_codec/byte_reader.cpp
    src/codec/byte_codec/byte_writer.cpp
    src/codec/checksum/checksum.cpp
    src/codec/escape/escape_codec.cpp
    src/codec/frame/frame_codec.cpp
    src/codec/stream/stream_decoder.cpp
)
add_library(commprotocol::commcodec ALIAS commcodec)
target_include_directories(commcodec PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_compile_features(commcodec PUBLIC cxx_std_17)

add_library(protoengine
    src/engine/schema/schema_codec.cpp
    src/engine/protocol_validator.cpp
    src/engine/protocol_engine.cpp
)
add_library(commprotocol::protoengine ALIAS protoengine)
target_include_directories(protoengine PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(protoengine PUBLIC commcodec)

# Shared format-neutral conversion and validation entry point. Keep it out of
# core-only builds where neither external configuration adapter is enabled.
if(PROTO_BUILD_JSON OR PROTO_BUILD_TOML)
    add_library(proto_config_common STATIC
        src/config_common/protocol_definition_parser.cpp
    )
    target_include_directories(proto_config_common PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    target_link_libraries(proto_config_common PRIVATE protoengine)
endif()

# ============================================================
# TOML configuration adapter (vendored toml++ single header)
# ============================================================
if(PROTO_BUILD_TOML)
    add_library(proto_config_toml
        src/config_toml/toml_config_loader.cpp
    )
    add_library(commprotocol::proto_config_toml ALIAS proto_config_toml)
    target_include_directories(proto_config_toml PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    )
    target_include_directories(proto_config_toml SYSTEM PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/tomlplusplus
    )
    target_link_libraries(proto_config_toml
        PUBLIC protoengine
        PRIVATE proto_config_common
    )
endif()

# Boost.JSON
if(PROTO_BUILD_JSON)
    find_path(BOOST_JSON_INCLUDE_DIR boost/json.hpp REQUIRED)
    file(STRINGS "${BOOST_JSON_INCLUDE_DIR}/boost/version.hpp" _boost_version_line REGEX "^#define BOOST_VERSION ")
    string(REGEX MATCH "[0-9]+" BOOST_VERSION_NUMBER "${_boost_version_line}")
    if(BOOST_VERSION_NUMBER LESS 107500)
        message(FATAL_ERROR "Boost.JSON 1.75+ headers are required; found Boost version ${BOOST_VERSION_NUMBER}")
    endif()
    add_library(proto_config_json
        src/config_json/boost_json_impl.cpp
        src/config_json/json_config_loader.cpp
    )
    add_library(commprotocol::proto_config_json ALIAS proto_config_json)
    target_include_directories(proto_config_json PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
        PRIVATE ${BOOST_JSON_INCLUDE_DIR}
    )
    target_link_libraries(proto_config_json PUBLIC protoengine PRIVATE proto_config_common)
    target_compile_definitions(proto_config_json PRIVATE BOOST_JSON_NO_LIB)
endif()

# Convenience aggregate target for applications that need the complete stack.
add_library(commprotocol INTERFACE)
add_library(commprotocol::commprotocol ALIAS commprotocol)
target_link_libraries(commprotocol INTERFACE protoengine)
if(PROTO_BUILD_JSON)
    target_link_libraries(commprotocol INTERFACE proto_config_json)
endif()
if(PROTO_BUILD_TOML)
    target_link_libraries(commprotocol INTERFACE proto_config_toml)
endif()

if(PROTO_BUILD_APP)
    if(NOT PROTO_BUILD_JSON AND NOT PROTO_BUILD_TOML)
        message(FATAL_ERROR "PROTO_BUILD_APP requires at least one config adapter (JSON or TOML)")
    endif()
    add_executable(protoctl app/protoctl/main.cpp)
    if(PROTO_BUILD_JSON)
        target_link_libraries(protoctl PRIVATE proto_config_json)
        target_compile_definitions(protoctl PRIVATE PROTOCTL_HAS_JSON=1)
    endif()
    if(PROTO_BUILD_TOML)
        target_link_libraries(protoctl PRIVATE proto_config_toml)
        target_compile_definitions(protoctl PRIVATE PROTOCTL_HAS_TOML=1)
    endif()
endif()

if(PROTO_BUILD_EXAMPLES)
    if(PROTO_BUILD_JSON)
        add_executable(proto_integration_example examples/cpp_integration/main.cpp)
        target_link_libraries(proto_integration_example PRIVATE proto_config_json)
    endif()
    if(PROTO_BUILD_TOML)
        add_executable(proto_toml_integration_example examples/toml_smoke_test.cpp)
        target_link_libraries(proto_toml_integration_example PRIVATE proto_config_toml)
    endif()
endif()

if(PROTO_BUILD_TESTS)
    enable_testing()
    if(NOT PROTO_BUILD_JSON)
        message(FATAL_ERROR "PROTO_BUILD_TESTS currently requires PROTO_BUILD_JSON=ON for JSON/TOML consistency tests")
    endif()
    add_executable(comm_protocol_tests tests/test_main.cpp)
    target_link_libraries(comm_protocol_tests PRIVATE proto_config_json)
    target_include_directories(comm_protocol_tests PRIVATE ${BOOST_JSON_INCLUDE_DIR})
    target_compile_definitions(comm_protocol_tests PRIVATE
        BX5_CONFIG_PATH="${CMAKE_CURRENT_SOURCE_DIR}/configs/bx5_6k/protocol.json"
        CUSTOM_CONFIG_PATH="${CMAKE_CURRENT_SOURCE_DIR}/configs/custom_rs485_demo/protocol.json"
    )
    if(PROTO_BUILD_TOML)
        target_link_libraries(comm_protocol_tests PRIVATE proto_config_toml)
        target_compile_definitions(comm_protocol_tests PRIVATE
            PROTO_BUILD_TOML_TESTS=1
            BX5_TOML_CONFIG_PATH="${CMAKE_CURRENT_SOURCE_DIR}/configs/bx5_6k/protocol.toml"
            CUSTOM_TOML_CONFIG_PATH="${CMAKE_CURRENT_SOURCE_DIR}/configs/custom_rs485_demo/protocol.toml"
        )
    endif()
    add_test(NAME comm_protocol_tests COMMAND comm_protocol_tests)
    if(PROTO_BUILD_APP AND PROTO_BUILD_TOML)
        add_test(NAME protoctl_toml_info
            COMMAND $<TARGET_FILE:protoctl> --config
                ${CMAKE_CURRENT_SOURCE_DIR}/configs/bx5_6k/protocol.toml info)
        add_test(NAME protoctl_toml_ping_encode
            COMMAND $<TARGET_FILE:protoctl> --config
                ${CMAKE_CURRENT_SOURCE_DIR}/configs/bx5_6k/protocol.toml encode ping
                --header "{\"device_type\":254,\"data_len\":5}")
        add_test(NAME protoctl_toml_ping_decode
            COMMAND $<TARGET_FILE:protoctl> --config
                ${CMAKE_CURRENT_SOURCE_DIR}/configs/bx5_6k/protocol.toml decode --hex
                "A5 A5 A5 A5 A5 A5 A5 A5 01 00 00 80 00 00 00 00 00 00 FE 02 05 00 A2 00 01 00 00 68 F8 5A")
        add_test(NAME protoctl_toml_custom_nested_encode
            COMMAND $<TARGET_FILE:protoctl> --config
                ${CMAKE_CURRENT_SOURCE_DIR}/configs/custom_rs485_demo/protocol.toml encode write_registers
                --header "{\"flags\":1,\"session_id\":4660}"
                --data "{\"register_address\":32,\"meta\":{\"version\":1,\"flags\":{\"volatile\":true,\"persist\":false}},\"count\":2,\"values\":[32639,32126]}")
    endif()
endif()

set(_proto_compile_targets commcodec protoengine)
foreach(optional_target proto_config_common proto_config_json proto_config_toml protoctl proto_integration_example proto_toml_integration_example comm_protocol_tests)
    if(TARGET ${optional_target})
        list(APPEND _proto_compile_targets ${optional_target})
    endif()
endforeach()
foreach(target ${_proto_compile_targets})
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4)
        if(PROTO_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
        if(PROTO_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endforeach()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
install(TARGETS commprotocol EXPORT commprotocolTargets)
install(TARGETS commcodec protoengine
    EXPORT commprotocolTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
if(PROTO_BUILD_JSON OR PROTO_BUILD_TOML)
    install(TARGETS proto_config_common EXPORT commprotocolTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    )
endif()
if(PROTO_BUILD_JSON)
    install(TARGETS proto_config_json EXPORT commprotocolTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    )
endif()
if(PROTO_BUILD_TOML)
    install(TARGETS proto_config_toml EXPORT commprotocolTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    )
endif()
if(PROTO_BUILD_TOML)
    install(FILES third_party/tomlplusplus/LICENSE
        DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/commprotocol/tomlplusplus)
endif()
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
set(COMMPROTOCOL_INSTALL_CMAKEDIR ${CMAKE_INSTALL_LIBDIR}/cmake/commprotocol)
configure_package_config_file(
    cmake/commprotocolConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/commprotocolConfig.cmake
    INSTALL_DESTINATION ${COMMPROTOCOL_INSTALL_CMAKEDIR}
)
write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/commprotocolConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(EXPORT commprotocolTargets NAMESPACE commprotocol:: DESTINATION ${COMMPROTOCOL_INSTALL_CMAKEDIR})
install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/commprotocolConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/commprotocolConfigVersion.cmake
    DESTINATION ${COMMPROTOCOL_INSTALL_CMAKEDIR}
)
if(PROTO_BUILD_APP)
    install(TARGETS protoctl RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
