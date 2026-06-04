#ifndef WIFI_DRIVER_H
#define WIFI_DRIVER_H

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

/**
 * @brief Initialize WiFi related services (mDNS, listener task)
 * 
 * @param input_queue Queue to send incoming WiFi sensor data
 * @return esp_err_t 
 */
esp_err_t wifi_manager_init(QueueHandle_t input_queue);

/**
 * @brief Send a command string to a WiFi device via UDP
 * 
 * @param ip_addr The target IP address string (e.g., "192.168.1.50")
 * @param cmd The command payload
 * @return esp_err_t 
 */
esp_err_t wifi_manager_send_cmd(const char* ip_addr, const char* cmd);

#endif // WIFI_DRIVER_H