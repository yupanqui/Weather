#ifndef GATEWAY_TYPES_H
#define GATEWAY_TYPES_H

#include <stdint.h>
#include <stddef.h>

/**
 * @brief Input sources for the gateway
 */
typedef enum {
    INPUT_SOURCE_BLE_CMD,      // Mobile App commands via GATT
    INPUT_SOURCE_BLE_BEACON,   // BLE Sensor beacons via scanning
    INPUT_SOURCE_RF_433,       // CC1120 433MHz sensors
    INPUT_SOURCE_RF_868,       // CC1120 868MHz sensors
    INPUT_SOURCE_ZIGBEE,       // ESP32-H2 Zigbee data
    INPUT_SOURCE_WIFI,         // WiFi sensors
    INPUT_SOURCE_MQTT          // Cloud/Broker commands
} input_source_t;

/**
 * @brief Device hardware identity (Independent of Nickname)
 */
typedef struct {
    input_source_t source;
    char hardware_id[20];    // IEEE, MAC, or IP
} device_identity_t;

/**
 * @brief Unified message structure for the central queue
 */
typedef struct {
    input_source_t source;
    uint8_t data[256];
    size_t data_len;
    int64_t timestamp;
} gateway_msg_t;

#endif // GATEWAY_TYPES_H
