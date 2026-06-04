#ifndef CC1120_DRIVER_H
#define CC1120_DRIVER_H

#include "spi_driver.h"

/**
 * @brief CC1120 Configuration structure for multi-instance support
 */
typedef struct {
    spi_host_device_t host;
    int miso_pin;
    int mosi_pin;
    int sclk_pin;
    int cs_pin;
    int freq_hz;
} cc1120_config_t;

/**
 * @brief Initialize a CC1120 module instance
 * 
 * @param config Configuration for the instance
 * @param handle Pointer to store the SPI device handle
 * @return esp_err_t 
 */
esp_err_t cc1120_init(const cc1120_config_t *config, spi_device_handle_t *handle);

/**
 * @brief Write to a CC1120 register
 */
esp_err_t cc1120_write_reg(spi_device_handle_t handle, uint16_t addr, uint8_t data);

/**
 * @brief Read from a CC1120 register
 */
esp_err_t cc1120_read_reg(spi_device_handle_t handle, uint16_t addr, uint8_t *data);

/**
 * @brief Send a strobe command to CC1120
 */
esp_err_t cc1120_strobe(spi_device_handle_t handle, uint8_t strobe);

/**
 * @brief Read data from the RX FIFO
 */
esp_err_t cc1120_read_fifo(spi_device_handle_t handle, uint8_t *data, size_t length);

/**
 * @brief Configure CC1120 GPIO pin functionality
 */
esp_err_t cc1120_set_gpio_config(spi_device_handle_t handle, uint8_t gpio_num, uint8_t cfg_val);

/**
 * @brief Set the RSSI threshold for Carrier Sense (Noise discrimination)
 */
esp_err_t cc1120_set_rssi_threshold(spi_device_handle_t handle, int8_t threshold_dbm);

/**
 * @brief Disable sync word requirement (Promiscuous/Sniffer mode)
 */
esp_err_t cc1120_disable_sync_word(spi_device_handle_t handle);

/**
 * @brief Set the Preamble Quality Threshold (PQT)
 */
esp_err_t cc1120_set_pqt_threshold(spi_device_handle_t handle, uint8_t threshold);

/**
 * @brief Configure radio for OOK modulation mode
 */
esp_err_t cc1120_set_ook_mode(spi_device_handle_t handle);

#endif // CC1120_DRIVER_H
