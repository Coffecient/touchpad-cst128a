// SPDX-FileCopyrightText: 2026 Coffecient
// SPDX-License-Identifier: MIT

#ifndef CST128A_REPORT_H
#define CST128A_REPORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    CST128A_REPORT_SIZE = 27,
    CST128A_MAX_RECORDS = 4,
};

typedef struct {
    uint16_t x;
    uint16_t y;
    uint8_t id;
    bool touching;
    bool confidence;
} cst128a_contact_t;

typedef struct {
    cst128a_contact_t contacts[CST128A_MAX_RECORDS];
    uint16_t scan_time_raw; /**< Kept for diagnostics; may not advance. */
    uint8_t record_count;  /**< Number of populated records, including lift-off records. */
    bool button_pressed;  /**< Single physical button signal, independent of record_count. */
} cst128a_report_t;

/** Decode one complete 0x04 input report for the 0x2C module. False leaves out unchanged. */
bool cst128a_decode_report(const uint8_t *data, size_t length, cst128a_report_t *out);

#ifdef __cplusplus
}
#endif

#endif
