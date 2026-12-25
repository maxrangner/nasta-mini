cmake_minimum_required(VERSION 3.16)

project(nasta_mini_tests LANGUAGES C CXX)

enable_testing()

set(UNITY_DIR "${CMAKE_CURRENT_LIST_DIR}/../third_party/unity")
set(UNITY_SRC "${UNITY_DIR}/src/unity.c")

if(NOT EXISTS "${UNITY_SRC}")
    message(FATAL_ERROR "Unity source not found: ${UNITY_SRC}")
endif()

add_library(unity STATIC
    "${UNITY_SRC}"
)

target_include_directories(unity PUBLIC
    "${UNITY_DIR}/src"
)

function(add_host_test target_name)
    cmake_parse_arguments(ARG "" "" "SOURCES;INCLUDE_DIRS" ${ARGN})

    add_executable(${target_name}
        ${ARG_SOURCES}
    )

    target_include_directories(${target_name} PRIVATE
        ${ARG_INCLUDE_DIRS}
    )

    set_target_properties(${target_name} PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED YES
    )

    target_link_libraries(${target_name} PRIVATE unity)

    add_test(NAME ${target_name} COMMAND ${target_name})
endfunction()

add_host_test(nasta_mini_common_unit_tests
    SOURCES
        main/common_unit_tests_main.cpp
        ../components/common/test/settings_unit_test.cpp
        ../components/common/test/utils_unit_test.cpp
        ../components/common/test/settings_storage_unit_test.cpp
        ../components/common/utils.cpp
        ../components/common/settings_storage.cpp
        support/nvs_fake.cpp
    INCLUDE_DIRS
        support
        ../components/common
)

add_host_test(nasta_mini_system_manager_host_integration_tests
    SOURCES
        main/system_manager_host_integration_tests_main.cpp
        ../components/system_manager/system_manager.cpp
        ../components/system_manager/screen_policy.cpp
        ../components/system_manager/test/system_manager_host_integration_test.cpp
        ../components/common/countdown.cpp
        ../components/common/sl_time.cpp
        ../components/common/sun_times.cpp
        ../components/event_log/boot_history.cpp
        support/event_log_stub.cpp
    INCLUDE_DIRS
        support
        ../components/common
        ../components/event_log
        ../components/display
        ../components/system_manager
        ../components/button_driver
)

add_host_test(nasta_mini_display_unit_tests
    SOURCES
        main/display_unit_tests_main.cpp
        ../components/display/display.cpp
        ../components/display/scenes.cpp
        ../components/display/test/display_unit_test.cpp
        ../components/common/crc32.cpp
    INCLUDE_DIRS
        support
        ../components/common
        ../components/display
)
target_compile_definitions(nasta_mini_display_unit_tests PRIVATE
    FIXTURE_DIR="${CMAKE_CURRENT_LIST_DIR}/fixtures"
)

add_host_test(nasta_mini_event_log_unit_tests
    SOURCES
        main/event_log_unit_tests_main.cpp
        ../components/event_log/test/event_log_unit_test.cpp
        ../components/event_log/log_record.cpp
        ../components/event_log/log_ring.cpp
        ../components/event_log/log_queue.cpp
        ../components/event_log/log_text.cpp
        ../components/common/sl_time.cpp
    INCLUDE_DIRS
        ../components/event_log
        ../components/common
)

add_host_test(nasta_mini_connection_policy_unit_tests
    SOURCES
        main/connection_policy_unit_tests_main.cpp
        ../components/network_manager/test/connection_policy_unit_test.cpp
        ../components/network_manager/connection_policy.cpp
        ../components/network_manager/test/connection_machine_unit_test.cpp
        ../components/network_manager/connection_machine.cpp
        ../components/event_log/test/boot_history_unit_test.cpp
        ../components/event_log/boot_history.cpp
    INCLUDE_DIRS
        ../components/network_manager
        ../components/event_log
        ../components/common
)

add_host_test(nasta_mini_screen_unit_tests
    SOURCES
        main/screen_unit_tests_main.cpp
        ../components/system_manager/screen_policy.cpp
        ../components/system_manager/test/screen_policy_unit_test.cpp
        ../components/button_driver/test/button_press_unit_test.cpp
    INCLUDE_DIRS
        support
        ../components/common
        ../components/system_manager
        ../components/button_driver
)

add_host_test(nasta_mini_portal_unit_tests
    SOURCES
        main/portal_unit_tests_main.cpp
        ../components/network_manager/portal_http.cpp
        ../components/network_manager/test/portal_http_unit_test.cpp
        ../components/network_manager/setup_api.cpp
        ../components/network_manager/test/setup_api_unit_test.cpp
        ../components/network_manager/stop_list.cpp
        ../components/network_manager/test/stop_list_unit_test.cpp
        ../components/common/utils.cpp
        ../components/common/json_reader.cpp
        ../components/common/crc32.cpp
    INCLUDE_DIRS
        ../components/network_manager
        ../components/common
)

# What SL sends: the JSON reader, the departures parser, the gzip reading and
# the countdown, against the real replies in test/fixtures/sl.
add_host_test(nasta_mini_sl_data_unit_tests
    SOURCES
        main/sl_data_unit_tests_main.cpp
        ../components/common/json_reader.cpp
        ../components/common/test/json_reader_unit_test.cpp
        ../components/common/utils.cpp
        ../components/network_manager/departure_parser.cpp
        ../components/network_manager/test/departure_parser_unit_test.cpp
        ../components/common/crc32.cpp
        ../components/common/sl_time.cpp
        ../components/common/test/sl_time_unit_test.cpp
        ../components/common/sun_times.cpp
        ../components/common/test/sun_times_unit_test.cpp
        ../components/common/countdown.cpp
        ../components/common/test/countdown_unit_test.cpp
        ../components/network_manager/gzip_stream.cpp
        ../components/network_manager/test/gzip_stream_unit_test.cpp
        support/test_inflate.cpp
    INCLUDE_DIRS
        support
        ../components/network_manager
        ../components/common
)
target_compile_definitions(nasta_mini_sl_data_unit_tests PRIVATE
    FIXTURE_DIR="${CMAKE_CURRENT_LIST_DIR}/fixtures"
)
