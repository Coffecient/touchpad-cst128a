# CST128-A 触摸板驱动与 ESP32-S3 实验

用于一块采用 CST128-A 的笔记本触摸板。它在 **7 位 I²C 地址 `0x2C`** 上用低有效 `INT` 提示数据就绪，直接读取 27 字节可获得多指坐标、触点状态和一个实体按键信号。不适用于同名但采用不同寄存器协议的触摸屏模组。

- [ESP-IDF 组件接入方式](components/cst128a/README.md)：在已有 I²C 总线上初始化、读帧、释放设备；纯 C 解码部分可单独移植。
- [接线照片、帧格式与实测结果](docs/cst128a-0x2c-protocol.md)：包括原始报告示例、HID 描述符和多指复测。
- [ESP32-S3 示例](main/main.cpp)：演示中断采集和串口日志，不实现双指滚动或 USB 鼠标。

## 快速运行

| 触摸板 | ESP32-S3 |
| --- | --- |
| VDD | `3V3` |
| GND | `GND` |
| SDA | `GPIO4` |
| SCL | `GPIO5` |
| INT | `GPIO6` |
| NC | 不接 |

使用 ESP-IDF 6.1。接好线后，在 ESP-IDF 环境下运行（把 `PORT` 换成开发板串口，例如 `COM6` 或 `/dev/ttyUSB0`）：

```sh
idf.py set-target esp32s3
idf.py -p PORT flash monitor
```

串口速率为 `115200`。触摸时输出 `contacts=...` 和原始坐标；实体按键输出 `button=down` / `button=up`。两个并联的实体开关共用一个按键信号，无需另接 GPIO。

## 许可

[MIT](LICENSE)。
