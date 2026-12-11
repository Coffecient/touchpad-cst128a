// SPDX-FileCopyrightText: 2026 Coffecient
// SPDX-License-Identifier: MIT

#ifndef CST128A_H
#define CST128A_H

#include "cst128a_report.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    CST128A_I2C_ADDRESS = 0x2C, /**< Fixed 7-bit address for this board profile. */
    CST128A_DEFAULT_SCL_HZ = 400000,
    CST128A_DEFAULT_TIMEOUT_MS = 20,
};

typedef struct cst128a_device *cst128a_handle_t;

typedef struct {
    gpio_num_t int_gpio;   /**< Caller configures this pin as an active-low input. */
    uint32_t scl_speed_hz; /**< Zero uses CST128A_DEFAULT_SCL_HZ. */
    int timeout_ms;       /**< Zero uses CST128A_DEFAULT_TIMEOUT_MS; must not be negative. */
} cst128a_config_t;

typedef enum {
    CST128A_READ_OK,              /**< Valid report, possibly with zero contacts. */
    CST128A_READ_NOT_READY,       /**< INT was high; no I2C transfer was made. */
    CST128A_READ_BAD_REPORT,      /**< Transfer succeeded but the bytes failed protocol checks. */
    CST128A_READ_IO_ERROR,        /**< I2C transfer failed; see io_error, if supplied. */
    CST128A_READ_INVALID_ARGUMENT,
} cst128a_read_status_t;

/** Probe 0x2C and attach a device to a caller-owned bus. Only sets out_handle on success. */
esp_err_t cst128a_init(i2c_master_bus_handle_t bus, const cst128a_config_t *config,
                       cst128a_handle_t *out_handle);

/**
 * Try one direct read from task context. Non-OK results leave out unchanged.
 * Optional io_error is set only for CST128A_READ_IO_ERROR.
 * Serialize reads and deinit on the same handle.
 */
cst128a_read_status_t cst128a_read(cst128a_handle_t handle, cst128a_report_t *out, esp_err_t *io_error);

/** Detach the device; leaves the caller's bus and GPIO configuration alone. */
esp_err_t cst128a_deinit(cst128a_handle_t handle);

#ifdef __cplusplus
}
#endif

#endif
