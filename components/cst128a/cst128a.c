// SPDX-FileCopyrightText: 2026 Coffecient
// SPDX-License-Identifier: MIT

#include "cst128a.h"

#include <stdlib.h>

struct cst128a_device {
    i2c_master_dev_handle_t i2c_device;
    gpio_num_t int_gpio;
    int timeout_ms;
};

esp_err_t cst128a_init(i2c_master_bus_handle_t bus, const cst128a_config_t *config,
                       cst128a_handle_t *out_handle)
{
    if (bus == NULL || config == NULL || out_handle == NULL || config->timeout_ms < 0 ||
        !GPIO_IS_VALID_GPIO(config->int_gpio)) {
        return ESP_ERR_INVALID_ARG;
    }

    const int timeout_ms = config->timeout_ms == 0 ? CST128A_DEFAULT_TIMEOUT_MS : config->timeout_ms;
    esp_err_t error = i2c_master_probe(bus, CST128A_I2C_ADDRESS, timeout_ms);
    if (error != ESP_OK) {
        return error;
    }

    cst128a_handle_t handle = malloc(sizeof(*handle));
    if (handle == NULL) {
        return ESP_ERR_NO_MEM;
    }

    const i2c_device_config_t i2c_config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = CST128A_I2C_ADDRESS,
        .scl_speed_hz = config->scl_speed_hz == 0 ? CST128A_DEFAULT_SCL_HZ : config->scl_speed_hz,
    };
    error = i2c_master_bus_add_device(bus, &i2c_config, &handle->i2c_device);
    if (error != ESP_OK) {
        free(handle);
        return error;
    }

    handle->int_gpio = config->int_gpio;
    handle->timeout_ms = timeout_ms;
    *out_handle = handle;
    return ESP_OK;
}

cst128a_read_status_t cst128a_read(cst128a_handle_t handle, cst128a_report_t *out, esp_err_t *io_error)
{
    if (handle == NULL || out == NULL) {
        return CST128A_READ_INVALID_ARGUMENT;
    }
    if (gpio_get_level(handle->int_gpio) != 0) {
        return CST128A_READ_NOT_READY;
    }

    uint8_t bytes[CST128A_REPORT_SIZE];
    const esp_err_t error = i2c_master_receive(handle->i2c_device, bytes, sizeof(bytes), handle->timeout_ms);
    if (error != ESP_OK) {
        if (io_error != NULL) {
            *io_error = error;
        }
        return CST128A_READ_IO_ERROR;
    }

    return cst128a_decode_report(bytes, sizeof(bytes), out) ? CST128A_READ_OK : CST128A_READ_BAD_REPORT;
}

esp_err_t cst128a_deinit(cst128a_handle_t handle)
{
    if (handle == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    const esp_err_t error = i2c_master_bus_rm_device(handle->i2c_device);
    if (error == ESP_OK) {
        free(handle);
    }
    return error;
}
