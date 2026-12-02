| Supported target | ESP32 |
| ---------------- | ----- |

# MiniCenter Firmware

The firmware echoes serial input on UART0 and runs an AHT20 temperature and humidity test.

## Build on another computer

Install ESP-IDF 6.0 and its toolchain for ESP32. On Linux or macOS, open a
terminal in the project directory, replace `/path/to/esp-idf` with your own
installation path, and run:

```bash
source /path/to/esp-idf/export.sh
idf.py set-target esp32
idf.py build
```

On Windows, run the idf.py commands from an ESP-IDF terminal. In VS Code,
select the ESP32 target and configure your local ESP-IDF path and serial port.

Use `idf.py set-target esp32` on a fresh checkout. ESP-IDF generates a local
`sdkconfig`. For the board's serial tests, create a local `sdkconfig.defaults`
with these settings before generating `sdkconfig`:

```ini
CONFIG_IDF_TARGET="esp32"
CONFIG_ESP_CONSOLE_UART_CUSTOM=y
CONFIG_ESP_CONSOLE_UART_BAUDRATE=115200
CONFIG_ESPTOOLPY_MONITOR_BAUD=115200
CONFIG_FREERTOS_HZ=1000
```

Both local files are ignored by Git.

## AHT20 读数测试

1. 按 SENSOR 页接线。AHT20 的 VDD 接 `3V3`，GND 共地，SDA 接 `GPIO21`，SCL 接 `GPIO22`。SDA 和 SCL 各通过一颗 4.7 kΩ 电阻上拉到 `3V3`。
2. 用 ESP-IDF 插件编译并烧录，打开 **115200 baud** 串口监视器并复位。启动时应显示 `AHT20 ready at 0x38`，随后每两秒输出类似 `Temperature: 24.60 C, humidity: 51.20 %RH` 的读数。
3. 在室温下连续观察至少 10 组读数，确认没有 I²C 或 CRC 报错。把拧干的湿纸巾靠近传感器开口，避免接触芯片，观察湿度上升，移开后观察回落。有参考温湿度计时，可在同一位置对比稳定读数。
4. 启动时报 `ESP_ERR_NOT_FOUND` 时，检查 3V3、共地、SDA/SCL 是否接反，以及两根线上是否有外部上拉。读数时报 `ESP_ERR_INVALID_CRC` 时，优先检查接线和总线干扰。`ESP_ERR_INVALID_STATE` 表示芯片返回的校准或 OTP 校验状态无效，本次读数不采用。

`main` 建立 I²C 总线并调用 `aht20_init()` 和 `aht20_read()`，协议实现集中在 `components/aht20/aht20.c`。测量流程以[奥松 AHT20 B5 手册](https://aosong.com/userfiles/files/media/AHT20%E6%B8%A9%E6%B9%BF%E5%BA%A6%E4%BC%A0%E6%84%9F%E5%99%A8%E8%AF%B4%E6%98%8E%E4%B9%A6%E4%B8%AD%E6%96%87%E7%89%88%20B5-202406.pdf#page=11)为准。

## Project layout

The project keeps its existing `hello_world` build name.

ESP-IDF projects are built using CMake. The project build configuration is contained in `CMakeLists.txt` files that provide set of directives and instructions describing the project's source files and targets (executable, library, or both).

Below is short explanation of remaining files in the project folder.

```
├── CMakeLists.txt
├── components
│   └── aht20
│       ├── CMakeLists.txt
│       ├── aht20.c
│       └── include/aht20.h
├── main
│   ├── CMakeLists.txt
│   └── hello_world_main.c
└── README.md                  This is the file you are currently reading
```

For more information on structure and contents of ESP-IDF projects, please refer to Section [Build System](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-guides/build-system.html) of the ESP-IDF Programming Guide.

## Troubleshooting

* Program upload failure

    * Hardware connection is not correct: run `idf.py -p PORT monitor`, and reboot your board to see if there are any output logs.
    * The baud rate for downloading is too high: lower your baud rate in the `menuconfig` menu, and try again.

## Technical support and feedback

Please use the following feedback channels:

* For technical queries, go to the [esp32.com](https://esp32.com/) forum
* For a feature request or bug report, create a [GitHub issue](https://github.com/espressif/esp-idf/issues)

We will get back to you as soon as possible.
