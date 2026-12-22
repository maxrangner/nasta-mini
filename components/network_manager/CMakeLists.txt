idf_component_register(
    SRCS "network_manager.cpp" "setup_portal.cpp" "connection_policy.cpp" "connection_machine.cpp" "portal_http.cpp"
    INCLUDE_DIRS "."
    REQUIRES common wifi_interface esp_http_client esp_http_server esp-tls cjson esp_netif lwip event_log app_update bootloader_support esp_timer
)
