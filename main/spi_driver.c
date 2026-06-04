#include "spi_driver.h"
#include <string.h>

esp_err_t spi_bus_init(spi_host_device_t host, int mosi_pin, int miso_pin, int sclk_pin) {
    spi_bus_config_t buscfg = {
        .miso_io_num = miso_pin,
        .mosi_io_num = mosi_pin,
        .sclk_io_num = sclk_pin,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4096,
    };
    return spi_bus_initialize(host, &buscfg, SPI_DMA_CH_AUTO);
}

esp_err_t spi_bus_add_device_to_bus(spi_host_device_t host, int cs_pin, int freq_hz, int mode, spi_device_handle_t *handle) {
    spi_device_interface_config_t devcfg = {
        .clock_speed_hz = freq_hz,
        .mode = mode,
        .spics_io_num = cs_pin,
        .queue_size = 7,
    };
    return spi_bus_add_device(host, &devcfg, handle);
}

esp_err_t spi_transfer(spi_device_handle_t handle, const uint8_t *tx_data, uint8_t *rx_data, size_t length) {
    if (length == 0) return ESP_OK;
    
    spi_transaction_t t;
    memset(&t, 0, sizeof(t));
    t.length = length * 8;
    t.tx_buffer = tx_data;
    t.rx_buffer = rx_data;
    
    return spi_device_transmit(handle, &t);
}
