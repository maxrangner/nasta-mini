#include "nvs.h"

#include <cstring>
#include <map>
#include <string>
#include <vector>

static std::map<std::string, std::vector<uint8_t>> s_values;   // "namespace/key"
static std::vector<std::string> s_handles;                     // handle - 1 -> namespace
static int s_writes_left = -1;

static std::string fullKey(nvs_handle_t handle, const char* key) {
    return s_handles.at(handle - 1) + "/" + key;
}

static esp_err_t get(nvs_handle_t handle, const char* key, void* value, size_t* length) {
    auto found = s_values.find(fullKey(handle, key));
    if (found == s_values.end()) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    if (value == nullptr) {
        *length = found->second.size();
        return ESP_OK;
    }
    if (*length < found->second.size()) {
        return ESP_ERR_NVS_INVALID_LENGTH;
    }
    memcpy(value, found->second.data(), found->second.size());
    *length = found->second.size();
    return ESP_OK;
}

static esp_err_t set(nvs_handle_t handle, const char* key, const void* value, size_t length) {
    if (s_writes_left == 0) {
        return ESP_FAIL;
    }
    if (s_writes_left > 0) {
        s_writes_left--;
    }
    const uint8_t* bytes = static_cast<const uint8_t*>(value);
    s_values[fullKey(handle, key)] = std::vector<uint8_t>(bytes, bytes + length);
    return ESP_OK;
}

esp_err_t nvs_open(const char* name, nvs_open_mode_t mode, nvs_handle_t* handle) {
    if (mode == NVS_READONLY) {
        // Like the real one: a namespace nothing was written to doesn't exist.
        bool exists = false;
        for (const auto& entry : s_values) {
            exists = exists || entry.first.rfind(std::string(name) + "/", 0) == 0;
        }
        if (!exists) {
            return ESP_ERR_NVS_NOT_FOUND;
        }
    }
    s_handles.push_back(name);
    *handle = static_cast<nvs_handle_t>(s_handles.size());
    return ESP_OK;
}

void nvs_close(nvs_handle_t) {}

esp_err_t nvs_commit(nvs_handle_t) {
    return ESP_OK;
}

esp_err_t nvs_erase_all(nvs_handle_t handle) {
    std::string prefix = s_handles.at(handle - 1) + "/";
    for (auto entry = s_values.begin(); entry != s_values.end();) {
        entry = entry->first.rfind(prefix, 0) == 0 ? s_values.erase(entry) : ++entry;
    }
    return ESP_OK;
}

esp_err_t nvs_get_u8(nvs_handle_t handle, const char* key, uint8_t* value) {
    size_t length = sizeof(*value);
    return get(handle, key, value, &length);
}

esp_err_t nvs_set_u8(nvs_handle_t handle, const char* key, uint8_t value) {
    return set(handle, key, &value, sizeof(value));
}

esp_err_t nvs_get_u32(nvs_handle_t handle, const char* key, uint32_t* value) {
    size_t length = sizeof(*value);
    return get(handle, key, value, &length);
}

esp_err_t nvs_set_u32(nvs_handle_t handle, const char* key, uint32_t value) {
    return set(handle, key, &value, sizeof(value));
}

esp_err_t nvs_get_str(nvs_handle_t handle, const char* key, char* value, size_t* length) {
    return get(handle, key, value, length);
}

esp_err_t nvs_set_str(nvs_handle_t handle, const char* key, const char* value) {
    return set(handle, key, value, strlen(value) + 1);
}

esp_err_t nvs_get_blob(nvs_handle_t handle, const char* key, void* value, size_t* length) {
    return get(handle, key, value, length);
}

esp_err_t nvs_set_blob(nvs_handle_t handle, const char* key, const void* value, size_t length) {
    return set(handle, key, value, length);
}

void nvsFakeReset() {
    s_values.clear();
    s_handles.clear();
    s_writes_left = -1;
}

void nvsFakeFailAfter(int writes) {
    s_writes_left = writes;
}

bool nvsFakeHasKey(const char* name, const char* key) {
    return s_values.count(std::string(name) + "/" + key) > 0;
}
