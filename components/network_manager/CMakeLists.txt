idf_component_register(
    SRCS "network_manager.cpp" "network_setup.cpp" "setup_portal.cpp" "connection_policy.cpp"
         "connection_machine.cpp" "portal_http.cpp" "setup_api.cpp" "setup_jobs.cpp" "stop_list.cpp"
         "stop_store.cpp" "departure_parser.cpp" "gzip_stream.cpp" "rom_inflater.cpp" "http_fetch.cpp"
    INCLUDE_DIRS "."
    REQUIRES common wifi_interface esp_http_client esp_http_server esp-tls esp_netif lwip event_log
             app_update bootloader_support esp_timer esp_partition esp_rom
)

# The setup page is gzipped at build time and served as is (Content-Encoding: gzip).
idf_build_get_property(python PYTHON)
set(setup_page_src "${CMAKE_CURRENT_SOURCE_DIR}/web/setup.html")
set(setup_page_gz "${CMAKE_CURRENT_BINARY_DIR}/setup.html.gz")
add_custom_command(
    OUTPUT "${setup_page_gz}"
    COMMAND "${python}" "${CMAKE_CURRENT_SOURCE_DIR}/web/gzip_file.py" "${setup_page_src}" "${setup_page_gz}"
    DEPENDS "${setup_page_src}" "${CMAKE_CURRENT_SOURCE_DIR}/web/gzip_file.py"
    VERBATIM
)
add_custom_target(setup_page_gz DEPENDS "${setup_page_gz}")
add_dependencies(${COMPONENT_LIB} setup_page_gz)
target_add_binary_data(${COMPONENT_LIB} "${setup_page_gz}" BINARY DEPENDS setup_page_gz)
