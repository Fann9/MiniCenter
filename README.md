# BH1750 光照测试

ESP32 通过 I²C 读取 ROHM BH1750FVI-TR（WSOF-6）的 16 位光照数据。UART0 保留原有的输入回显，并以 115200 baud、8N1 每秒输出一条照度读数。

## 接线与地址

| 信号 | ESP32 接线 |
| --- | --- |
| VCC | 3.3 V |
| GND | GND |
| SDA | GPIO21 |
| SCL | GPIO22 |

SDA 和 SCL 与 `humi` 分支相同，各接一个到 3.3 V 的上拉电阻。若模块或底板已有上拉，使用现有的上拉即可。

ADDR 为低电平时，7 位 I²C 地址为 `0x23`。ADDR 为高电平时，地址为 `0x5C`。程序先探测 `0x23`，无应答时再探测 `0x5C`。裸芯片的 DVI（5 脚）同时是 I²C 逻辑参考和复位端。按手册的 VCC/DVI 上电时序设计，确保 VCC 上电后 DVI 保持低电平至少 1 µs。 [ROHM BH1750FVI 技术手册，第 6、10、13 页](https://www.mouser.com/datasheet/2/348/bh1750fvi-e-186247.pdf#page=6)

## 编译和测试

使用 ESP-IDF 6.0 的 ESP32 工具链。从新的终端在工程目录运行以下命令，替换 SDK 路径和串口号。在 Windows 上用 ESP-IDF 终端，直接执行 `idf.py` 命令。

```bash
source /path/to/esp-idf/export.sh
idf.py set-target esp32
idf.py build
idf.py -p PORT flash monitor
```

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

启动后应看到实际响应的 I²C 地址和每秒一条照度读数，例如：

```text
I (...) bh1750_test: BH1750 ready at 0x23 (SDA GPIO21, SCL GPIO22)
I (...) bh1750_test: Illuminance: 125.00 lx
```

遮住传感器后读数应降低，移开遮挡后应回升。若初始化失败，检查供电、共地、上拉和 ADDR 电平后重新复位。

固件发送 `0x10` 启动连续高分辨率测量，等待 200 ms 后首次读取。结果高字节在前，以默认测量时间寄存器设置按 `raw / 1.2` 换算为 lx。 [ROHM BH1750FVI 技术手册，第 7 页](https://www.mouser.com/datasheet/2/348/bh1750fvi-e-186247.pdf#page=7)
