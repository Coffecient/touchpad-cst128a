# CST128-A 触摸板驱动（ESP-IDF）

适用于 7 位 I²C 地址为 `0x2C`、通过低有效 `INT` 上报 27 字节 `0x04` 报告的 CST128-A 触摸板。本组件不支持同名的 `0x38` / `0x48` 寄存器式触摸屏模组。

## 接入

1. 将本目录放进工程的 `components/`，调用它的组件在 `idf_component_register` 中声明 `PRIV_REQUIRES cst128a`（公共头文件也要暴露它时用 `REQUIRES`）。
2. 创建 I²C master bus，并把触摸板的 `INT` 配置为带上拉的输入。驱动只把设备挂到传入的总线上，不创建总线、任务或 GPIO ISR。原板接线见[协议报告](../../docs/cst128a-0x2c-protocol.md#0-实物接线esp32-s3)。
3. 从任务中调用 `cst128a_read()`。可以像[项目示例](../../main/main.cpp)那样由 GPIO 下降沿唤醒任务，并定期复查 `INT`，避免它持续低电平时漏读。不要在 GPIO ISR 内调用读帧 API。

```c
#include "cst128a.h"

// bus 已创建，GPIO6 已配置为输入。
cst128a_handle_t touch;
const cst128a_config_t config = { .int_gpio = GPIO_NUM_6 };
ESP_ERROR_CHECK(cst128a_init(bus, &config, &touch));

cst128a_report_t frame;
esp_err_t io_error;
cst128a_read_status_t status = cst128a_read(touch, &frame, &io_error);
if (status == CST128A_READ_OK) {
    // 读取 frame.contacts[0..record_count)，用 touching 区分接触和抬手。
    // 即使 record_count 为 0，也要读取 frame.button_pressed。
} else if (status == CST128A_READ_IO_ERROR) {
    // io_error 是 ESP-IDF I²C 驱动返回的具体错误。
}

// 停止采集、确保没有正在进行的读取后，只释放触摸板设备。
ESP_ERROR_CHECK(cst128a_deinit(touch));
```

默认设备速率为 400 kHz，单次 I²C 超时为 20 ms；`cst128a_config_t` 可覆盖。初始化只探测 `0x2C`，不会读取描述符、发送复位或切换输入模式。

| 返回值 | 含义 |
| --- | --- |
| `CST128A_READ_OK` | 有效报告，可能没有触点；按键状态仍有效。 |
| `CST128A_READ_NOT_READY` | `INT` 为高，本次没有发起 I²C 事务。 |
| `CST128A_READ_BAD_REPORT` | I²C 已读完，内容不符合本驱动的报告结构检查。 |
| `CST128A_READ_IO_ERROR` | I²C 传输失败；可选的 `io_error` 返回具体错误。 |
| `CST128A_READ_INVALID_ARGUMENT` | 设备句柄或报告输出指针为空。 |

非 `OK` 返回不修改输出报告，也不代表手指抬起。`record_count` 是有效**记录**数，不等于当前接触数；`confidence` 不参与过滤。坐标保持原始单位；`scan_time_raw` 仅供诊断，在本板抓包中可以保持不变。

## 移植到其他 MCU

只需编译 [cst128a_report.c](cst128a_report.c)，并把 [cst128a_report.h](include/cst128a_report.h) 所在目录加入头文件搜索路径。这两份文件仅依赖标准 C。平台端等 `INT` 为低后，从 `0x2C` 直接读取完整的 `CST128A_REPORT_SIZE` 字节，再传给 `cst128a_decode_report()`；收到无效报告或 I²C 失败时保留上次有效状态。STM32 的传输层不在本组件内。
