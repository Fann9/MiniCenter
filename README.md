| Supported target | ESP32 |
| ---------------- | ----- |

# MiniCenter Firmware

Reads temperature and humidity from the AHT20 and illuminance from the
BH1750FVI-TR on one I²C bus at 3 Hz. UART0 uses 115200 baud, 8N1, to send
VOFA+ FireWater frames and echo input lines.
The board's GPIO32 LED alternates between one second on and one second off.
The LCD cycles through full-screen red, green, and blue.

## Build on another computer

Install ESP-IDF 6.0 and its toolchain for ESP32. On Linux or macOS, open a
terminal in the project directory, replace `/path/to/esp-idf` with your own
installation path, and run:

```bash
source /path/to/esp-idf/export.sh
idf.py -D IDF_TARGET=esp32 build
```

On Windows, open an ESP-IDF terminal and run the same `idf.py` command in the
project directory. Use `idf.py build` for subsequent builds. Git ignores the
generated `sdkconfig` and any local `sdkconfig.defaults`. Set your local
ESP-IDF path and serial port in the ESP-IDF extension if you use VS Code.

## How to use example

Connect both sensors to SDA on GPIO21 and SCL on GPIO22. Use 3.3 V for the
sensor supply, share ground with the ESP32, and ensure both bus lines are
pulled up to 3.3 V. The AHT20 uses the 7-bit address `0x38`. The board ties
the BH1750 ADDR pin low for `0x23`. The firmware tries `0x5C` if `0x23` does
not respond. [ROHM BH1750FVI datasheet, page 10](https://www.mouser.com/datasheet/2/348/bh1750fvi-e-186247.pdf#page=10)

Replace `PORT` with the board's serial port and run:

```bash
idf.py -p PORT flash
```

In VOFA+, select the serial port, set it to 115200 baud, 8N1, and select the
**FireWater** data engine. Bind `ch0` to temperature (°C), `ch1` to relative
humidity (%RH), and `ch2` to illuminance (lx). Each complete sample produces
one comma-separated frame ending in `\r\n`. [VOFA+ FireWater format](https://vofa.plus/docs/learning/dataengines/firewater/)

```text
sensors:24.60,51.20,125.00
```

If either sensor cannot provide a fresh reading, that cycle omits the
FireWater frame. Startup and read errors appear as text diagnostics. Cover
the BH1750 and verify that `ch2` drops. To check UART echo, send a text line
such as `ping` followed by a newline.


## 全屏三色测试

屏幕为金逸晨 T190X7-C30-01，170 × 320，30 针排线。代码按商品资料的 8 位 8080 接法和项目原理图 LCD 页配置。

| LCD 信号 | FPC 脚 | 项目接法 |
| --- | --- | --- |
| IM2、IM1 | 3、4 | 接地，选 8 位 8080 |
| RESX | 5 | ESP32 EN，固件使用软件复位 |
| CSX | 6 | 接地 |
| DCX、WRX | 7、8 | GPIO26、GPIO18 |
| RDX | 9 | 10 kΩ 上拉到 3V3 |
| DB0～DB7 | 11～18 | GPIO23、27、25、2、12、33、5、15 |

1. 编译、烧录并打开 115200 baud 串口监视器。
2. 上电后观察 LCD 是否依次全屏显示红、绿、蓝，每色约 1 秒，三秒一轮。确认四边都填满，颜色均匀。三色循环在独立任务中运行。每帧日志使用调试级别，便于串口连续输出 FireWater 数据。
3. 仅背光亮时检查排线方向、IM1/IM2、RESX、RDX，并确认 WRX 有写脉冲。画面有边带或颜色不匹配时，先核对 DB0～DB7，再核对代码中的列偏移、RGB/BGR 和反色设置。

`main` 调用 [LCD 测试组件](components/lcd/lcd_color_test.c)。组件使用 ESP-IDF 的 i80 和 ST7789 驱动，按 8 行一块发送 RGB565。列偏移 35、行偏移 0、RGB 顺序和开启反色参考了同分辨率并口实例，实际颜色和四边覆盖需上板确认。[金逸晨模组](https://goldenmorninglcd.com/tft-display/1.9-inch-170x320-st7789p3-t190x7-c30-01/) · [Sitronix ST7789P3 手册](https://cdn.nextion.tech/wp-content/uploads/2025/12/ST7789P3_SPEC_V1.0.pdf) · [LILYGO 并口实例](https://github.com/Xinyuan-LilyGO/T-Display-S3/blob/main/examples/Arduino_GFXDemo/Arduino_GFXDemo.ino)

## Example folder contents

[hello_world_main.c](main/hello_world_main.c) starts a sensor task that owns
the shared bus and publishes the latest readings and their status in a
protected global structure. A separate serial task copies that structure
and queues formatted output and echo data for the UART driver to transmit.
The [AHT20](components/aht20) and [BH1750](components/bh1750) components
handle each sensor's I²C protocol and conversion.

ESP-IDF projects are built using CMake. The project build configuration is contained in `CMakeLists.txt` files that provide set of directives and instructions describing the project's source files and targets (executable, library, or both).

Below is short explanation of remaining files in the project folder.

```
├── CMakeLists.txt
├── components
│   ├── aht20                  AHT20 I²C driver
│   ├── bh1750                 BH1750 I²C driver
│   ├── lcd                    ST7789 color test
│   └── status_led             GPIO32 LED driver
├── pytest_hello_world.py      Hardware test for periodic sensor output
├── main
│   ├── CMakeLists.txt
│   └── hello_world_main.c
└── README.md                  This is the file you are currently reading
```

For more information on structure and contents of ESP-IDF projects, please refer to Section [Build System](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-guides/build-system.html) of the ESP-IDF Programming Guide.

## Troubleshooting

- If the upload fails, check the USB connection and the selected serial port.
- If the monitor output is garbled, match the ESP-IDF console and monitor baud
  rates to the application's 115200 baud in `menuconfig` and rebuild.
- If sensor setup fails, check power, ground, SDA/SCL pull-ups and ADDR.

## Technical support and feedback

Please use the following feedback channels:

* For technical queries, go to the [esp32.com](https://esp32.com/) forum
* For a feature request or bug report, create a [GitHub issue](https://github.com/espressif/esp-idf/issues)

We will get back to you as soon as possible.
