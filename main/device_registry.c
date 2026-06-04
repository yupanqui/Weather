#include "device_registry.h"
#include "zigbee_manager.h"
#include <string.h>
#include <stdlib.h>
#include "esp_log.h"
#include "nvs.h"
#include "cJSON.h" // For state_cache

static const char *TAG = "DEV_REG";

typedef struct device_node {
    char nick[32];
    input_source_t source;
    char hardware_id[20];
    cJSON *state_cache; // Stores last reported values for all attributes of this device
    struct device_node *next;
} device_node_t;

static device_node_t *registry_cache = NULL;

static void add_to_cache(const char* nick, input_source_t source, const char* hardware_id) {
    device_node_t *node = malloc(sizeof(device_node_t));
    if (node) {
        strncpy(node->nick, nick, sizeof(node->nick)-1);
        node->source = source;
        strncpy(node->hardware_id, hardware_id, sizeof(node->hardware_id)-1);
        node->state_cache = cJSON_CreateObject(); // Initialize empty JSON object for state
        node->next = registry_cache;
        registry_cache = node;
    }
}

void device_registry_update_attribute_state(const char* nick, const char* ep_label, const char* clus_name, const char* attr_name, const char* val) {
    device_node_t *curr = registry_cache;
    while (curr) {
        if (strcmp(curr->nick, nick) == 0) {
            if (curr->state_cache) {
                char full_attr_path[64]; // e.g., "Main_Light.OnOff.State"
                snprintf(full_attr_path, sizeof(full_attr_path), "%s.%s.%s", ep_label, clus_name, attr_name);
                
                cJSON *item = cJSON_GetObjectItem(curr->state_cache, full_attr_path);
                if (item) {
                    cJSON_SetValuestring(item, val);
                } else {
                    cJSON_AddStringToObject(curr->state_cache, full_attr_path, val);
                }
                ESP_LOGD(TAG, "Updated state for %s.%s: %s", nick, full_attr_path, val);
            }
            return;
        }
        curr = curr->next;
    }
}

const char* device_registry_get_attribute_state(const char* nick, const char* full_attr_path) {
    device_node_t *curr = registry_cache;
    while (curr) {
        if (strcmp(curr->nick, nick) == 0 && curr->state_cache) {
            cJSON *item = cJSON_GetObjectItemCaseSensitive(curr->state_cache, full_attr_path);
            if (cJSON_IsString(item)) return item->valuestring;
        }
        curr = curr->next;
    }
    return NULL; // Return NULL if not found
}

const char* device_registry_get_endpoint_label(const char* device_nick, const char* ep_str) {
    device_node_t *curr = registry_cache;
    while (curr) {
        if (strcmp(curr->nick, device_nick) == 0) {
            // Delegate to protocol-specific manager to get the label
            if (curr->source == INPUT_SOURCE_ZIGBEE) {
                return zigbee_manager_get_endpoint_label(device_nick, ep_str);
            }
            // Add cases for BLE and WiFi here when their managers are ready
            // else if (curr->source == INPUT_SOURCE_BLE_BEACON) {
            //     return ble_manager_get_endpoint_label(device_nick, ep_str);
            // }
            // else if (curr->source == INPUT_SOURCE_WIFI) {
            //     return wifi_manager_get_endpoint_label(device_nick, ep_str);
            // }
        }
        curr = curr->next;
    }
    return ep_str; // Fallback to raw endpoint string if device not found or protocol not handled
}

esp_err_t device_registry_init(void) {
    nvs_iterator_t it = NULL;
    if (nvs_entry_find("nvs", "dev_reg", NVS_TYPE_STR, &it) != ESP_OK) {
        it = NULL;
    }
    while (it != NULL) {
        nvs_entry_info_t info;
        nvs_entry_info(it, &info);
        nvs_handle_t handle;
        char val[32];
        size_t len = sizeof(val);
        if (nvs_open("dev_reg", NVS_READONLY, &handle) == ESP_OK) {
            if (nvs_get_str(handle, info.key, val, &len) == ESP_OK) {
                char *saveptr;
                char *src_str = strtok_r(val, ";", &saveptr);
                char *id_str = strtok_r(NULL, ";", &saveptr);
                if (src_str && id_str) {
                    add_to_cache(info.key, (input_source_t)atoi(src_str), id_str);
                }
            }
            nvs_close(handle);
        }
        if (nvs_entry_next(&it) != ESP_OK) {
            it = NULL;
        }
    }
    ESP_LOGI(TAG, "Device Registry: RAM cache loaded from NVS.");
    return ESP_OK;
}

esp_err_t device_registry_register(const char* nick, input_source_t source, const char* hardware_id) {
    if (strlen(nick) > 15) {
        ESP_LOGE(TAG, "Nickname too long for NVS key");
        return ESP_ERR_INVALID_ARG;
    }

    nvs_handle_t handle;
    if (nvs_open("dev_reg", NVS_READWRITE, &handle) != ESP_OK) return ESP_FAIL;
    char value[32];
    snprintf(value, sizeof(value), "%d;%s", source, hardware_id);
    nvs_set_str(handle, nick, value);
    nvs_commit(handle);
    nvs_close(handle);

    device_registry_unregister(nick); // Update RAM if exists
    add_to_cache(nick, source, hardware_id);
    return ESP_OK;
}

esp_err_t device_registry_unregister(const char* nick) {
    nvs_handle_t handle;
    if (nvs_open("dev_reg", NVS_READWRITE, &handle) == ESP_OK) {
        nvs_erase_key(handle, nick);
        nvs_commit(handle);
        nvs_close(handle);
    }
    device_node_t **curr = &registry_cache;
    while (*curr) {
        if (strcmp((*curr)->nick, nick) == 0) {
            device_node_t *to_free = *curr;
            *curr = (*curr)->next;
            if (to_free->state_cache) cJSON_Delete(to_free->state_cache);
            free(to_free);
            return ESP_OK;
        }
        curr = &((*curr)->next);
    }
    return ESP_ERR_NOT_FOUND;
}

esp_err_t device_registry_get_by_nick(const char* nick, device_identity_t *out_info) {
    device_node_t *curr = registry_cache;
    while (curr) {
        if (strcmp(curr->nick, nick) == 0) {
            out_info->source = curr->source;
            strncpy(out_info->hardware_id, curr->hardware_id, sizeof(out_info->hardware_id)-1);
            return ESP_OK;
        }
        curr = curr->next;
    }
    return ESP_ERR_NOT_FOUND;
}

esp_err_t device_registry_get_nick(input_source_t source, const char* hardware_id, char* out_nick, size_t max_len) {
    device_node_t *curr = registry_cache;
    while (curr) {
        if (curr->source == source && strcmp(curr->hardware_id, hardware_id) == 0) {
            strncpy(out_nick, curr->nick, max_len);
            return ESP_OK;
        }
        curr = curr->next;
    }
    return ESP_ERR_NOT_FOUND;
}

static const char* source_to_str(input_source_t source) {
    switch(source) {
        case INPUT_SOURCE_ZIGBEE: return "ZIGBEE";
        case INPUT_SOURCE_WIFI: return "WIFI";
        case INPUT_SOURCE_BLE_BEACON: return "BLE";
        default: return "OTHER";
    }
}

void device_registry_list_json(char *buffer, size_t max_len) {
    int offset = snprintf(buffer, max_len, "DEVICE_LIST:[");
    device_node_t *curr = registry_cache;
    bool first = true;
    while (curr && offset < max_len - 64) {
        if (!first) offset += snprintf(buffer + offset, max_len - offset, ",");
        offset += snprintf(buffer + offset, max_len - offset, 
                           "{\"nick\":\"%s\",\"proto\":\"%s\"}", 
                           curr->nick, source_to_str(curr->source));
        curr = curr->next;
        first = false;
    }
    snprintf(buffer + offset, max_len - offset, "]");
}