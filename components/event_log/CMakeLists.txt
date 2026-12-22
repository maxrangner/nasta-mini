idf_component_register(
    SRCS "event_log.cpp" "log_record.cpp" "log_ring.cpp" "log_queue.cpp" "log_text.cpp" "boot_history.cpp"
    INCLUDE_DIRS "."
    REQUIRES common esp_partition espcoredump esp_timer log heap freertos esp_system
)
