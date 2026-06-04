#include "ble_manager.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sys/param.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "gateway_types.h"

static const char *TAG = "BLE_MANAGER";
static uint8_t ble_addr_type;
static QueueHandle_t gateway_queue = NULL;
static uint16_t current_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static uint16_t chr_val_handle;
static ble_on_connect_cb_t on_connect_cb = NULL;

// Pending BLE enrollment tracking
#define MAX_PENDING_BLE_DEVICES 10
typedef struct {
    char mac_str[18];
    uint8_t addr_type;
    char device_name[32];
    bool has_name;
    uint16_t manufacturer_id;
    bool has_manufacturer;
    char uuid_list[64];
    bool awaiting_name;
} ble_pending_device_t;

static ble_pending_device_t pending_ble_devices[MAX_PENDING_BLE_DEVICES];

static void db_save_ble_device(const char* nickname, const char* info_json) {
    nvs_handle_t handle;
    if (nvs_open("ble_db", NVS_READWRITE, &handle) == ESP_OK) {
        nvs_set_str(handle, nickname, info_json);
        nvs_commit(handle);
        nvs_close(handle);
        ESP_LOGI(TAG, "BLE Device '%s' saved to NVM", nickname);
    }
}

static bool is_ble_device_known(const char* mac_str) {
    nvs_handle_t handle;
    bool known = false;
    if (nvs_open("ble_db", NVS_READONLY, &handle) == ESP_OK) {
        size_t required_size;
        if (nvs_get_str(handle, mac_str, NULL, &required_size) == ESP_OK) {
            known = true;
        }
        nvs_close(handle);
    }
    return known;
}

void ble_manager_send_nvs_devices_to_app(void) {
    nvs_iterator_t it = NULL;
    esp_err_t err = nvs_entry_find("nvs", "ble_db", NVS_TYPE_STR, &it);
    while (err == ESP_OK) {
        nvs_entry_info_t info;
        nvs_entry_info(it, &info);

        nvs_handle_t handle;
        char value[256];
        size_t len = sizeof(value);
        if (nvs_open("ble_db", NVS_READONLY, &handle) == ESP_OK) {
            if (nvs_get_str(handle, info.key, value, &len) == ESP_OK) {
                char ble_msg[300];
                snprintf(ble_msg, sizeof(ble_msg), "NVS_DEV_LIST:%s", value);
                ble_manager_notify_app((const uint8_t*)ble_msg, strlen(ble_msg));
            }
            nvs_close(handle);
        }
        err = nvs_entry_next(&it);
    }
    nvs_release_iterator(it);
}

void ble_manager_finalize_enrollment(const char* mac_str, const char* name) {
    for (int i = 0; i < MAX_PENDING_BLE_DEVICES; i++) {
        if (pending_ble_devices[i].awaiting_name && strcmp(pending_ble_devices[i].mac_str, mac_str) == 0) {
            char manuf_field[32] = "";
            if (pending_ble_devices[i].has_manufacturer) {
                snprintf(manuf_field, sizeof(manuf_field), ",\"manuf\":\"0x%04X\"", pending_ble_devices[i].manufacturer_id);
            }
            
            char hw_name_field[64] = "";
            if (pending_ble_devices[i].has_name) {
                snprintf(hw_name_field, sizeof(hw_name_field), ",\"hw_name\":\"%s\"", pending_ble_devices[i].device_name);
            }
            
            char uuid_field[128] = "";
            if (pending_ble_devices[i].uuid_list[0] != '\0') {
                snprintf(uuid_field, sizeof(uuid_field), ",\"uuids\":\"%s\"", pending_ble_devices[i].uuid_list);
            }

            char json_info[384];
            snprintf(json_info, sizeof(json_info), "{\"mac\":\"%s\",\"name\":\"%s\",\"type\":\"BLE_BEACON\"%s%s%s}", mac_str, name, manuf_field, hw_name_field, uuid_field);
            db_save_ble_device(name, json_info);
            
            char ok_msg[64];
            snprintf(ok_msg, sizeof(ok_msg), "ENROLL_OK:BLE;%s", mac_str);
            ble_manager_notify_app((const uint8_t*)ok_msg, strlen(ok_msg));
            
            memset(&pending_ble_devices[i], 0, sizeof(ble_pending_device_t));
            return;
        }
    }
}

esp_err_t ble_manager_unpair_by_nickname(const char* name) {
    nvs_handle_t handle;
    if (nvs_open("ble_db", NVS_READWRITE, &handle) == ESP_OK) {
        esp_err_t err = nvs_erase_key(handle, name);
        nvs_commit(handle);
        nvs_close(handle);
        return err;
    }
    return ESP_FAIL;
}

esp_err_t ble_manager_rename_by_nickname(const char* old_name, const char* new_name) {
    nvs_handle_t handle;
    char value[256]; // JSON string
    size_t len = sizeof(value);
    if (nvs_open("ble_db", NVS_READWRITE, &handle) == ESP_OK) {
        if (nvs_get_str(handle, old_name, value, &len) == ESP_OK) {
            // Find and replace the name field in the JSON string
            char *name_start_ptr = strstr(value, "\"name\":\"");
            if (name_start_ptr) {
                name_start_ptr += strlen("\"name\":\"");
                char *name_end_ptr = strchr(name_start_ptr, '\"');
                if (name_end_ptr) {
                    // Construct new JSON string with updated name
                    char new_json[256];
                    int prefix_len = name_start_ptr - value;
                    strncpy(new_json, value, prefix_len);
                    new_json[prefix_len] = '\0';
                    
                    snprintf(new_json + prefix_len, sizeof(new_json) - prefix_len,
                             "%.*s\"%s",
                             MIN(strlen(new_name), 64), new_name, // Truncate new_name
                             name_end_ptr); // Append the rest of the string

                    // Erase old key and write new key
                    nvs_erase_key(handle, old_name);
                    esp_err_t err = nvs_set_str(handle, new_name, new_json);
                    nvs_commit(handle);
                    nvs_close(handle);
                    if (err == ESP_OK) {
                        ESP_LOGI(TAG, "BLE device renamed: '%s' to '%s'", old_name, new_name);
                        return ESP_OK;
                    } else {
                        ESP_LOGE(TAG, "Failed to write new BLE device name '%s' to NVS: %s", new_name, esp_err_to_name(err));
                        return err;
                    }
                }
            }
            nvs_close(handle);
        }
    }
    return ESP_ERR_NOT_FOUND;
}

static void handle_new_ble_discovery(struct ble_gap_event *event) {
    char mac_str[18];
    snprintf(mac_str, sizeof(mac_str), "%02x:%02x:%02x:%02x:%02x:%02x",
             event->disc.addr.val[5], event->disc.addr.val[4], event->disc.addr.val[3],
             event->disc.addr.val[2], event->disc.addr.val[1], event->disc.addr.val[0]);

    if (is_ble_device_known(mac_str)) return;

    char device_name[32] = "";
    bool has_name = false;
    char uuid_list[64] = "";
    // Extract Manufacturer Data using NimBLE helper
    uint16_t manufacturer_id = 0;
    bool has_manufacturer = false;
    struct ble_hs_adv_fields fields;
    if (ble_hs_adv_parse_fields(&fields, event->disc.data, event->disc.length_data) == 0) {
        if (fields.mfg_data_len >= 2) {
            // Il Company Identifier occupa i primi 2 byte (Little Endian)
            manufacturer_id = fields.mfg_data[0] | (fields.mfg_data[1] << 8);
            has_manufacturer = true;
        }
        if (fields.name != NULL) {
            size_t name_len = MIN(fields.name_len, sizeof(device_name) - 1);
            memcpy(device_name, fields.name, name_len);
            device_name[name_len] = '\0';
            has_name = true;
        }
        if (fields.num_uuids16 > 0) {
            for (int i = 0; i < fields.num_uuids16; i++) {
                char u_buf[6];
                snprintf(u_buf, sizeof(u_buf), "%04X", fields.uuids16[i].value);
                if (uuid_list[0] != '\0') strncat(uuid_list, ",", sizeof(uuid_list) - strlen(uuid_list) - 1);
                strncat(uuid_list, u_buf, sizeof(uuid_list) - strlen(uuid_list) - 1);
            }
        }
    }

    // Check if already in pending list
    int empty_slot = -1;
    for (int i = 0; i < MAX_PENDING_BLE_DEVICES; i++) {
        if (pending_ble_devices[i].awaiting_name && strcmp(pending_ble_devices[i].mac_str, mac_str) == 0) return;
        if (empty_slot == -1 && !pending_ble_devices[i].awaiting_name) empty_slot = i;
    }

    if (empty_slot != -1) {
        strncpy(pending_ble_devices[empty_slot].mac_str, mac_str, 17);
        pending_ble_devices[empty_slot].addr_type = event->disc.addr.type;
        strncpy(pending_ble_devices[empty_slot].device_name, device_name, sizeof(pending_ble_devices[empty_slot].device_name) - 1);
        pending_ble_devices[empty_slot].has_name = has_name;
        strncpy(pending_ble_devices[empty_slot].uuid_list, uuid_list, sizeof(pending_ble_devices[empty_slot].uuid_list) - 1);
        pending_ble_devices[empty_slot].manufacturer_id = manufacturer_id;
        pending_ble_devices[empty_slot].has_manufacturer = has_manufacturer;
        pending_ble_devices[empty_slot].awaiting_name = true;

        char manuf_field[32] = "";
        if (has_manufacturer) {
            snprintf(manuf_field, sizeof(manuf_field), ",\"manuf\":\"0x%04X\"", manufacturer_id);
        }
        
        char name_field[64] = "";
        if (has_name) {
            snprintf(name_field, sizeof(name_field), ",\"hw_name\":\"%s\"", device_name);
        }
        
        char uuid_field[128] = "";
        if (uuid_list[0] != '\0') {
            snprintf(uuid_field, sizeof(uuid_field), ",\"uuids\":\"%s\"", uuid_list);
        }

        char wait_msg[384];
        snprintf(wait_msg, sizeof(wait_msg), "WAIT_NAME:BLE;%s;{\"rssi\":%d%s%s%s}", mac_str, event->disc.rssi, manuf_field, name_field, uuid_field);
        ble_manager_notify_app((const uint8_t*)wait_msg, strlen(wait_msg));
        ESP_LOGI(TAG, "New BLE device discovered: %s (Name: %s, Manuf ID: 0x%04X, UUIDs: %s). Awaiting name.", mac_str, device_name, manufacturer_id, uuid_list);
    }
}

// Service/Char UUIDs
static const ble_uuid128_t gatt_svr_svc_uuid = BLE_UUID128_INIT(0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0a,0x0b,0x0c,0x0d,0x0e,0x0f,0x10);
static const ble_uuid128_t gatt_svr_chr_uuid = BLE_UUID128_INIT(0x11,0x12,0x13,0x14,0x15,0x16,0x17,0x18,0x19,0x1a,0x1b,0x1c,0x1d,0x1e,0x1f,0x20);

static int ble_manager_gap_event(struct ble_gap_event *event, void *arg);

static int gatt_svr_chr_access(uint16_t conn_handle, uint16_t attr_handle, struct ble_gatt_access_ctxt *ctxt, void *arg) {
    if (ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        ESP_LOGI(TAG, "GATT write received");
        if (gateway_queue) {
            gateway_msg_t msg = {
                .source = INPUT_SOURCE_BLE_CMD,
                .data_len = OS_MBUF_PKTLEN(ctxt->om),
                .timestamp = esp_timer_get_time()
            };
            size_t to_copy = msg.data_len > sizeof(msg.data) ? sizeof(msg.data) : msg.data_len;
            uint16_t out_len;
            ble_hs_mbuf_to_flat(ctxt->om, msg.data, to_copy, &out_len);
            msg.data_len = out_len;
            xQueueSend(gateway_queue, &msg, 0);
        }
    }
    return 0;
}

static const struct ble_gatt_svc_def gatt_svr_svcs[] = {
    {.type = BLE_GATT_SVC_TYPE_PRIMARY, .uuid = &gatt_svr_svc_uuid.u, .characteristics = (struct ble_gatt_chr_def[]) { 
        {.uuid = &gatt_svr_chr_uuid.u, 
         .access_cb = gatt_svr_chr_access, 
         .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_NOTIFY,
         .val_handle = &chr_val_handle}, 
        {0} 
    }}, 
    {0},
};

static void ble_manager_on_sync(void) {
    ble_hs_id_infer_auto(0, &ble_addr_type);
    ESP_LOGI(TAG, "BLE Synced");
    ble_manager_start_advertising();
    ble_manager_start_scanning();
}

static void ble_manager_host_task(void *param) {
    nimble_port_run();
}

esp_err_t ble_manager_init(QueueHandle_t input_queue) {
    gateway_queue = input_queue;
    memset(pending_ble_devices, 0, sizeof(pending_ble_devices));
    nimble_port_init();
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_gatts_count_cfg(gatt_svr_svcs);
    ble_gatts_add_svcs(gatt_svr_svcs);
    ble_hs_cfg.sync_cb = ble_manager_on_sync;
    nimble_port_freertos_init(ble_manager_host_task);
    return ESP_OK;
}

esp_err_t ble_manager_start_advertising(void) {
    struct ble_gap_adv_params adv_params;
    struct ble_hs_adv_fields fields;
    memset(&fields, 0, sizeof fields);
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name = (uint8_t *)"S3-Gateway";
    fields.name_len = strlen("S3-Gateway");
    fields.name_is_complete = 1;
    ble_gap_adv_set_fields(&fields);
    memset(&adv_params, 0, sizeof adv_params);
    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    int rc = ble_gap_adv_start(ble_addr_type, NULL, BLE_HS_FOREVER, &adv_params, ble_manager_gap_event, NULL);
    return rc == 0 ? ESP_OK : ESP_FAIL;
}

esp_err_t ble_manager_start_scanning(void) {
    struct ble_gap_disc_params disc_params;
    memset(&disc_params, 0, sizeof disc_params);
    disc_params.filter_duplicates = 1;
    disc_params.passive = 1;
    int rc = ble_gap_disc(ble_addr_type, BLE_HS_FOREVER, &disc_params, ble_manager_gap_event, NULL);
    return rc == 0 ? ESP_OK : ESP_FAIL;
}

esp_err_t ble_manager_notify_app(const uint8_t *data, size_t len) {
    if (current_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
        struct os_mbuf *om = ble_hs_mbuf_from_flat(data, len);
        if (om) {
            return ble_gatts_notify_custom(current_conn_handle, chr_val_handle, om);
        }
    }
    return ESP_FAIL;
}

esp_err_t ble_manager_send_cmd(const char* mac_str, const char* cmd) {
    ESP_LOGI(TAG, "Sending command %s to BLE device %s (Not fully implemented)", cmd, mac_str);
    return ESP_OK;
}

void ble_manager_register_on_connect_cb(ble_on_connect_cb_t cb) {
    on_connect_cb = cb;
}

static int ble_manager_gap_event(struct ble_gap_event *event, void *arg) {
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT: 
        ESP_LOGI(TAG, "Connected"); 
        if (event->connect.status == 0) {
            current_conn_handle = event->connect.conn_handle;
            if (on_connect_cb) on_connect_cb();
        } else {
            ble_manager_start_advertising(); 
        }
        break;
    case BLE_GAP_EVENT_DISCONNECT: 
        ESP_LOGI(TAG, "Disconnected"); 
        current_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        ble_manager_start_advertising(); 
        break;
    case BLE_GAP_EVENT_DISC: 
        handle_new_ble_discovery(event);
        
        if (gateway_queue) {
            gateway_msg_t msg = {
                .source = INPUT_SOURCE_BLE_BEACON,
                .data_len = event->disc.length_data,
                .timestamp = esp_timer_get_time()
            };
            size_t to_copy = msg.data_len > sizeof(msg.data) ? sizeof(msg.data) : msg.data_len;
            memcpy(msg.data, event->disc.data, to_copy);
            xQueueSend(gateway_queue, &msg, 0);
        }
        break;
    }
    return 0;
}
