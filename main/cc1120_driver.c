#include "cc1120_driver.h"
#include <string.h>

esp_err_t cc1120_init(const cc1120_config_t *config, spi_device_handle_t *handle) {
    if (config == NULL || handle == NULL) return ESP_ERR_INVALID_ARG;

    // Try to init bus. If multiple modules share same pins, only first init succeeds.
    // Subsequent calls return ESP_ERR_INVALID_STATE (bus already in use) which we can handle.
    esp_err_t ret = spi_bus_init(config->host, config->mosi_pin, config->miso_pin, config->sclk_pin);
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        return ret;
    }

    return spi_bus_add_device_to_bus(config->host, config->cs_pin, config->freq_hz, 0, handle);
}

esp_err_t cc1120_write_reg(spi_device_handle_t handle, uint16_t addr, uint8_t data) {
    uint8_t tx_data[3];
    size_t len;
    if (addr > 0xFF) {
        tx_data[0] = 0x2F;
        tx_data[1] = addr & 0xFF;
        tx_data[2] = data;
        len = 3;
    } else {
        tx_data[0] = addr & 0x7F;
        tx_data[1] = data;
        len = 2;
    }
    return spi_transfer(handle, tx_data, NULL, len);
}

esp_err_t cc1120_read_reg(spi_device_handle_t handle, uint16_t addr, uint8_t *data) {
    uint8_t tx_data[3] = {0};
    uint8_t rx_data[3] = {0};
    size_t len;
    if (addr > 0xFF) {
        tx_data[0] = 0x2F | 0x80;
        tx_data[1] = addr & 0xFF;
        len = 3;
    } else {
        tx_data[0] = (addr & 0x7F) | 0x80;
        len = 2;
    }
    esp_err_t ret = spi_transfer(handle, tx_data, rx_data, len);
    if (ret == ESP_OK) {
        *data = (addr > 0xFF) ? rx_data[2] : rx_data[1];
    }
    return ret;
}

esp_err_t cc1120_strobe(spi_device_handle_t handle, uint8_t strobe) {
    return spi_transfer(handle, &strobe, NULL, 1);
}

esp_err_t cc1120_read_fifo(spi_device_handle_t handle, uint8_t *data, size_t length) {
    uint8_t tx_header = 0xBF; // RX FIFO Burst Read header
    uint8_t *tx_buf = malloc(length + 1);
    uint8_t *rx_buf = malloc(length + 1);
    if (!tx_buf || !rx_buf) {
        free(tx_buf);
        free(rx_buf);
        return ESP_ERR_NO_MEM;
    }
    
    memset(tx_buf, 0, length + 1);
    tx_buf[0] = tx_header;
    
    esp_err_t ret = spi_transfer(handle, tx_buf, rx_buf, length + 1);
    if (ret == ESP_OK) {
        memcpy(data, &rx_buf[1], length);
    }
    
    free(tx_buf);
    free(rx_buf);
    return ret;
}

esp_err_t cc1120_set_gpio_config(spi_device_handle_t handle, uint8_t gpio_num, uint8_t cfg_val) {
    if (gpio_num > 3) return ESP_ERR_INVALID_ARG;
    
    // IOCFG registers are at 0x0000 (IOCFG3) to 0x0003 (IOCFG0)
    uint16_t addr = 0x0003 - gpio_num;
    return cc1120_write_reg(handle, addr, cfg_val);
}

esp_err_t cc1120_set_rssi_threshold(spi_device_handle_t handle, int8_t threshold_dbm) {
    // AGC_CS_THR is at extended address 0x2F + 0xC2
    // The register value is signed 8-bit.
    return cc1120_write_reg(handle, 0x2FC2, (uint8_t)threshold_dbm);
}

esp_err_t cc1120_disable_sync_word(spi_device_handle_t handle) {
    // SYNC_CFG0 is at extended address 0x2F + 0x08
    // Bits 4:2 are SYNC_MODE. Set to 000 for "No sync word search"
    uint8_t val;
    cc1120_read_reg(handle, 0x2F08, &val);
    val &= ~(0x07 << 2); // Clear bits 4:2
    return cc1120_write_reg(handle, 0x2F08, val);
}

esp_err_t cc1120_set_pqt_threshold(spi_device_handle_t handle, uint8_t threshold) {
    // PQT_CFG is at extended address 0x2F + 0x32
    // Bits 5:1 = PQT_THR, Bit 0 = PQT_EN
    uint8_t val = (threshold << 1) | 0x01;
    return cc1120_write_reg(handle, 0x2F32, val);
}

esp_err_t cc1120_set_ook_mode(spi_device_handle_t handle) {
    // MODCFG_DEV_E is at extended address 0x2F + 0x0B
    // Bits 5:3 = MOD_FORMAT. Set to 011 for ASK/OOK
    uint8_t val;
    cc1120_read_reg(handle, 0x2F0B, &val);
    val &= ~(0x07 << 3); // Clear MOD_FORMAT bits
    val |= (0x03 << 3);  // Set to 011 (ASK/OOK)
    return cc1120_write_reg(handle, 0x2F0B, val);
}
