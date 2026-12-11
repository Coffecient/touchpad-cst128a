// SPDX-FileCopyrightText: 2026 Coffecient
// SPDX-License-Identifier: MIT

#include <array>
#include <cstdio>
#include <cstdint>

#include "cst128a.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

namespace {
constexpr char kTag[] = "cst128a";
constexpr gpio_num_t kSda = GPIO_NUM_4;
constexpr gpio_num_t kScl = GPIO_NUM_5;
constexpr gpio_num_t kInt = GPIO_NUM_6;
constexpr TickType_t kIrqWatchdogTicks = pdMS_TO_TICKS(10);
constexpr int64_t kStatsIntervalUs = 2'000'000;
constexpr int64_t kLogIntervalUs = 20'000;
constexpr int64_t kHeldLogIntervalUs = 100'000;

struct Contact {
    unsigned id;
    unsigned x;
    unsigned y;
    bool confidence = true;

    bool operator==(const Contact &) const = default;
};

struct Frame {
    std::array<Contact, CST128A_MAX_RECORDS> contacts{};
    unsigned count = 0;
    bool button_pressed = false;

    bool operator==(const Frame &) const = default;
};

struct ReadStats {
    unsigned irq_edges = 0;
    unsigned irq_reads = 0;
    unsigned stale_edges = 0;
    unsigned low_reads = 0;
    unsigned valid_frames = 0;
    unsigned changed_frames = 0;
    unsigned touch_frames = 0;
    unsigned touch_downs = 0;
    unsigned touch_ups = 0;
    unsigned low_confidence_frames = 0;
    std::array<unsigned, CST128A_MAX_RECORDS + 1> active_count_frames{};
    unsigned multi_record_frames = 0;
    unsigned multi_to_single = 0;
    unsigned multi_to_single_with_lifts = 0;
    unsigned invalid_frames = 0;
    unsigned i2c_errors = 0;
    unsigned log_drops = 0;
    unsigned max_read_us = 0;
};

struct LogEvent {
    Frame frame{};
    ReadStats stats{};
    unsigned interval_ms = 0;
    bool int_low = false;
};

void log_frame(const Frame &frame)
{
    char points[1 + 36 * CST128A_MAX_RECORDS]{};
    size_t used = 0;
    for (unsigned i = 0; i < frame.count; ++i) {
        const Contact &contact = frame.contacts[i];
        const size_t remaining = sizeof(points) - used;
        const int written = std::snprintf(points + used, remaining, " id=%u x=%u y=%u",
                                          contact.id, contact.x, contact.y);
        if (written < 0 || static_cast<size_t>(written) >= remaining) {
            break;
        }
        used += static_cast<size_t>(written);
    }
    ESP_LOGI(kTag, "contacts=%u%s", frame.count, points);
}

void log_report_task(void *context)
{
    const auto queue = static_cast<QueueHandle_t>(context);
    Frame last_logged;
    bool have_logged = false;
    int64_t last_log_at = 0;
    bool last_button_pressed = false;
    LogEvent event;
    for (;;) {
        if (xQueueReceive(queue, &event, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (event.interval_ms != 0) {
            const ReadStats &s = event.stats;
            ESP_LOGI(kTag, "perf %ums: irq_edges=%u irq_reads=%u stale_edges=%u low_reads=%u "
                           "valid=%u changed=%u invalid=%u i2c_errors=%u log_drops=%u max_read_us=%u int=%s",
                     event.interval_ms, s.irq_edges, s.irq_reads, s.stale_edges, s.low_reads,
                     s.valid_frames, s.changed_frames, s.invalid_frames, s.i2c_errors, s.log_drops,
                     s.max_read_us, event.int_low ? "low" : "high");
            if (s.touch_frames || s.touch_downs || s.touch_ups) {
                ESP_LOGI(kTag, "tracking: touch_frames=%u touch_down=%u touch_up=%u flag0_clear=%u",
                         s.touch_frames, s.touch_downs, s.touch_ups, s.low_confidence_frames);
                ESP_LOGI(kTag, "multi: active_frames[0..4]=%u/%u/%u/%u/%u records_2plus=%u "
                               "multi_to_single=%u with_explicit_lifts=%u",
                         s.active_count_frames[0], s.active_count_frames[1], s.active_count_frames[2],
                         s.active_count_frames[3], s.active_count_frames[4], s.multi_record_frames,
                         s.multi_to_single, s.multi_to_single_with_lifts);
            }
            continue;
        }

        if (event.frame.button_pressed != last_button_pressed) {
            ESP_LOGI(kTag, "button=%s", event.frame.button_pressed ? "down" : "up");
            last_button_pressed = event.frame.button_pressed;
        }

        const int64_t now = esp_timer_get_time();
        const int64_t since_last = now - last_log_at;
        if (!have_logged || event.frame.count != last_logged.count ||
            (event.frame.contacts != last_logged.contacts && since_last >= kLogIntervalUs) ||
            (event.frame.count != 0 && since_last >= kHeldLogIntervalUs)) {
            log_frame(event.frame);
            last_logged = event.frame;
            have_logged = true;
            last_log_at = now;
        }
    }
}

void touch_irq(void *context)
{
    BaseType_t wake = pdFALSE;
    vTaskNotifyGiveFromISR(static_cast<TaskHandle_t>(context), &wake);
    if (wake == pdTRUE) {
        portYIELD_FROM_ISR();
    }
}

Frame active_frame(const cst128a_report_t &report)
{
    Frame frame;
    frame.button_pressed = report.button_pressed;
    for (unsigned i = 0; i < report.record_count; ++i) {
        const cst128a_contact_t &contact = report.contacts[i];
        if (contact.touching) {
            frame.contacts[frame.count++] = {contact.id, contact.x, contact.y, contact.confidence};
        }
    }
    return frame;
}

void track_multitouch(ReadStats &stats, const cst128a_report_t &report, const Frame &previous, const Frame &frame)
{
    ++stats.active_count_frames[frame.count];
    stats.multi_record_frames += report.record_count >= 2;
    if (previous.count < 2 || frame.count != 1) {
        return;
    }

    ++stats.multi_to_single;
    unsigned dropped_ids = 0;
    for (unsigned i = 0; i < previous.count; ++i) {
        dropped_ids |= 1u << previous.contacts[i].id;
    }
    dropped_ids &= ~(1u << frame.contacts[0].id);

    unsigned lifted_ids = 0;
    for (unsigned i = 0; i < report.record_count; ++i) {
        const cst128a_contact_t &contact = report.contacts[i];
        if (!contact.touching) {
            lifted_ids |= 1u << contact.id;
        }
    }
    stats.multi_to_single_with_lifts += dropped_ids != 0 && (lifted_ids & dropped_ids) == dropped_ids;
}

void capture_reports(cst128a_handle_t device, QueueHandle_t log_queue)
{
    ReadStats stats;
    int64_t stats_started = esp_timer_get_time();
    Frame previous;
    bool have_frame = false;
    bool pending_frame_log = false;
    unsigned consecutive_i2c_errors = 0;

    for (;;) {
        const uint32_t edges = ulTaskNotifyTake(pdTRUE, kIrqWatchdogTicks);
        stats.irq_edges += edges;
        int64_t now = esp_timer_get_time();

        // A timeout also gives the driver a chance to check INT if it stayed
        // low across reports or an edge was missed.
        const int64_t read_started = now;
        cst128a_report_t report;
        esp_err_t io_error = ESP_OK;
        const cst128a_read_status_t status = cst128a_read(device, &report, &io_error);
        if (status == CST128A_READ_NOT_READY) {
            stats.stale_edges += edges;
            // Retry a missed enqueue even if the last report was a release
            // and the controller has since gone idle.
            if (pending_frame_log) {
                LogEvent event;
                event.frame = previous;
                pending_frame_log = xQueueSend(log_queue, &event, 0) != pdTRUE;
                stats.log_drops += pending_frame_log;
            }
        } else {
            stats.irq_reads += edges != 0;
            stats.low_reads += edges == 0;
            now = esp_timer_get_time();
            const auto read_us = static_cast<unsigned>(now - read_started);
            if (read_us > stats.max_read_us) {
                stats.max_read_us = read_us;
            }

            if (status == CST128A_READ_OK) {
                const Frame frame = active_frame(report);
                consecutive_i2c_errors = 0;
                ++stats.valid_frames;
                const bool changed = !have_frame || frame != previous;
                stats.changed_frames += changed;
                stats.touch_frames += frame.count != 0;
                stats.touch_downs += previous.count == 0 && frame.count != 0;
                stats.touch_ups += previous.count != 0 && frame.count == 0;
                track_multitouch(stats, report, previous, frame);
                for (unsigned i = 0; i < frame.count; ++i) {
                    if (!frame.contacts[i].confidence) {
                        ++stats.low_confidence_frames;
                        break;
                    }
                }
                if (changed || pending_frame_log || frame.count != 0) {
                    LogEvent event;
                    event.frame = frame;
                    pending_frame_log = xQueueSend(log_queue, &event, 0) != pdTRUE;
                    stats.log_drops += pending_frame_log;
                }
                previous = frame;
                have_frame = true;
            } else if (status == CST128A_READ_BAD_REPORT) {
                ++stats.invalid_frames;
                consecutive_i2c_errors = 0;
            } else if (status == CST128A_READ_IO_ERROR) {
                ++stats.i2c_errors;
                if (++consecutive_i2c_errors == 3) {
                    ESP_LOGW(kTag, "0x2C touch read failed: %s. Will probe again.", esp_err_to_name(io_error));
                    return;
                }
            } else {
                ESP_ERROR_CHECK(ESP_ERR_INVALID_ARG);
            }
        }

        if (now - stats_started >= kStatsIntervalUs) {
            LogEvent event;
            event.stats = stats;
            event.interval_ms = static_cast<unsigned>((now - stats_started) / 1000);
            event.int_low = gpio_get_level(kInt) == 0;
            if (xQueueSend(log_queue, &event, 0) == pdTRUE) {
                stats = {};
                stats_started = now;
            }
        }
    }
}

} // namespace

extern "C" void app_main()
{
    ESP_LOGI(kTag, "CST128-A demo: SDA=GPIO%d, SCL=GPIO%d, 0x2C INT=GPIO%d", kSda, kScl, kInt);
    vTaskDelay(pdMS_TO_TICKS(220));

    i2c_master_bus_config_t bus_config{};
    bus_config.i2c_port = I2C_NUM_0;
    bus_config.sda_io_num = kSda;
    bus_config.scl_io_num = kScl;
    bus_config.clk_source = I2C_CLK_SRC_DEFAULT;
    bus_config.glitch_ignore_cnt = 7;
    bus_config.flags.enable_internal_pullup = true;
    i2c_master_bus_handle_t bus = nullptr;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_config, &bus));

    const QueueHandle_t log_queue = xQueueCreate(24, sizeof(LogEvent));
    ESP_ERROR_CHECK(log_queue != nullptr ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(xTaskCreate(log_report_task, "touch_log", 4096, log_queue, 2, nullptr) == pdPASS
                        ? ESP_OK : ESP_ERR_NO_MEM);

    gpio_config_t input{};
    input.pin_bit_mask = 1ULL << kInt;
    input.mode = GPIO_MODE_INPUT;
    input.pull_up_en = GPIO_PULLUP_ENABLE;
    input.intr_type = GPIO_INTR_NEGEDGE;
    ESP_ERROR_CHECK(gpio_config(&input));
    ESP_ERROR_CHECK(gpio_install_isr_service(0));

    cst128a_config_t touch_config{};
    touch_config.int_gpio = kInt;
    const TaskHandle_t capture_task = xTaskGetCurrentTaskHandle();
    for (;;) {
        cst128a_handle_t device = nullptr;
        const esp_err_t error = cst128a_init(bus, &touch_config, &device);
        if (error == ESP_OK) {
            ESP_LOGI(kTag, "0x2C direct reports at %u Hz, active-low INT on GPIO%d.",
                     static_cast<unsigned>(CST128A_DEFAULT_SCL_HZ), kInt);

            const UBaseType_t previous_priority = uxTaskPriorityGet(nullptr);
            vTaskPrioritySet(nullptr, 6);
            ulTaskNotifyTake(pdTRUE, 0);
            ESP_ERROR_CHECK(gpio_isr_handler_add(kInt, touch_irq, capture_task));
            capture_reports(device, log_queue);
            ESP_ERROR_CHECK(gpio_isr_handler_remove(kInt));
            vTaskPrioritySet(nullptr, previous_priority);
            ESP_ERROR_CHECK(cst128a_deinit(device));
        } else {
            ESP_LOGW(kTag, "No touch controller at 0x2C: %s", esp_err_to_name(error));
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
