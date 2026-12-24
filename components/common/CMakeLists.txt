idf_component_register(
    SRCS "utils.cpp" "settings_storage.cpp" "json_reader.cpp"
    INCLUDE_DIRS "."
    REQUIRES nvs_flash esp_app_format
)
