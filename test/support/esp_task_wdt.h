#pragma once

// Host-test stand-in for the ESP-IDF task watchdog: nothing to watch here.
inline int esp_task_wdt_add(void*) { return 0; }
inline int esp_task_wdt_reset() { return 0; }
inline int esp_task_wdt_delete(void*) { return 0; }
