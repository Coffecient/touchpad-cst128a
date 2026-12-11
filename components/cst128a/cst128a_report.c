// SPDX-FileCopyrightText: 2026 Coffecient
// SPDX-License-Identifier: MIT

#include "cst128a_report.h"

enum {
    REPORT_ID = 0x04,
    REPORT_ID_OFFSET = 2,
    FIRST_CONTACT_OFFSET = 3,
    CONTACT_SIZE = 5,
    SCAN_TIME_OFFSET = FIRST_CONTACT_OFFSET + CONTACT_SIZE * CST128A_MAX_RECORDS,
    RECORD_COUNT_OFFSET = SCAN_TIME_OFFSET + 2,
    BUTTON_OFFSET = RECORD_COUNT_OFFSET + 1,
    CONFIDENCE_MASK = 0x01,
    TIP_SWITCH_MASK = 0x02,
    CONTACT_ID_SHIFT = 2,
    CONTACT_ID_MASK = 0x07,
    BUTTON_1_MASK = 0x01,
};

static uint16_t read_le16(const uint8_t *data)
{
    return (uint16_t)(data[0] | ((uint16_t)data[1] << 8));
}

bool cst128a_decode_report(const uint8_t *data, size_t length, cst128a_report_t *out)
{
    if (data == NULL || out == NULL || length != CST128A_REPORT_SIZE) {
        return false;
    }

    const uint8_t count = data[RECORD_COUNT_OFFSET];
    if (read_le16(data) != length || data[REPORT_ID_OFFSET] != REPORT_ID || count > CST128A_MAX_RECORDS) {
        return false;
    }
    if (count == 0 && (data[FIRST_CONTACT_OFFSET] & TIP_SWITCH_MASK)) {
        return false;
    }

    cst128a_report_t report = {
        .scan_time_raw = read_le16(data + SCAN_TIME_OFFSET),
        .record_count = count,
        .button_pressed = (data[BUTTON_OFFSET] & BUTTON_1_MASK) != 0,
    };
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *slot = data + FIRST_CONTACT_OFFSET + i * CONTACT_SIZE;
        const uint8_t flags = slot[0];
        const uint16_t x = read_le16(slot + 1);
        const uint16_t y = read_le16(slot + 3);
        if (i != 0 && flags == 0 && x == 0 && y == 0) {
            // An empty slot inside the reported prefix has been seen in mixed frames.
            return false;
        }
        report.contacts[i] = (cst128a_contact_t){
            .x = x,
            .y = y,
            .id = (flags >> CONTACT_ID_SHIFT) & CONTACT_ID_MASK,
            .touching = (flags & TIP_SWITCH_MASK) != 0,
            .confidence = (flags & CONFIDENCE_MASK) != 0,
        };
    }

    *out = report;
    return true;
}
