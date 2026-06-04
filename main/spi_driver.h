#ifndef SPI_DRIVER_H
#define SPI_DRIVER_H

#include <stdint.h>
#include <stddef.h>
#include "driver/spi_master.h"
#include "esp_err.h"

/**
 * @brief Initialize SPI bus
 */
esp_err_t spi_bus_init(spi_host_device_t host, int mosi_pin, int miso_pin, int sclk_pin);

/**
 * @brief Add device to SPI bus
 */
esp_err_t spi_bus_add_device_to_bus(spi_host_device_t host, int cs_pin, int freq_hz, int mode, spi_device_handle_t *handle);

/**
 * @brief Generic SPI transfer
 */
esp_err_t spi_transfer(spi_device_handle_t handle, const uint8_t *tx_data, uint8_t *rx_data, size_t length);

#endif // SPI_DRIVER_H
