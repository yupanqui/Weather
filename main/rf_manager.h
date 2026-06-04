#ifndef RF_MANAGER_H
#define RF_MANAGER_H

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "rf_protocols.h"

/**
 * @brief Initialize RF manager (CC1120 for 433 and 868 MHz)
 * 
 * This handles SPI configuration, GPIO interrupt setup, and radio task creation.
 * 
 * @param input_queue Queue to send incoming RF sensor data
 * @return esp_err_t 
 */
esp_err_t rf_manager_init(QueueHandle_t input_queue);

/**
 * @brief Attempt to identify the protocol from raw RF data
 * 
 * Uses the internal protocol database to match sync words and headers.
 * 
 * @param data Pointer to raw RF data
 * @param len Length of data
 * @return const rf_protocol_t* Pointer to protocol entry if found, NULL otherwise
 */
const rf_protocol_t* rf_manager_identify_protocol(const uint8_t *data, size_t len);

#endif // RF_MANAGER_H