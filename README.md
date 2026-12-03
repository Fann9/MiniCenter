| Supported target | ESP32 |
| ---------------- | ----- |

# MiniCenter Firmware

Reads temperature and humidity from the AHT20 and illuminance from the
BH1750FVI-TR on one I²C bus at 3 Hz. UART0 uses 115200 baud, 8N1, to report
Wi-Fi status and echo input lines.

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

The serial monitor reports Wi-Fi connection attempts, AP association, IPv4
assignment, and disconnect reasons. To resume FireWater output, enable
**Component config → MiniCenter → Print sensor values over UART (FireWater)**
in `idf.py menuconfig` and rebuild.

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


## MQTT 环境数据与卧室灯

ESP32 通过 2.4 GHz Wi-Fi 以 MQTT 3.1.1 客户端接入 Broker。App 输入房屋编号 `01`。设备每秒将最新一组完整的温度、湿度和照度以 QoS 0 主动发布到 `smr01`，传感器采样频率为 3 Hz。断线期间暂停主动发布，重连后从最新读数继续。设备订阅 `sm01`，收到该房屋的 `data` 请求时也会立即回复。所有字段都是字符串，`noise` 固定为 `"00"`，`pressure` 和 `concentration` 留空。

使用该板的电脑在 `components/house_mqtt/mqtt_local_config.h` 设置 Wi-Fi 和 Broker 凭据。这个文件由 Git 忽略。

```c
#define MINICENTER_WIFI_SSID "your-network"
#define MINICENTER_WIFI_PASSWORD "your-password"
#define MINICENTER_MQTT_USERNAME "your-broker-user"
#define MINICENTER_MQTT_PASSWORD "your-broker-password"
```

首次上电默认连接 `192.168.43.48:1883`。如果 NVS 已保存 Broker IP，则沿用保存的地址。Wi-Fi 连接失败或断开后，每隔 5 秒重试。MQTT 客户端也会在连接失败或断开后自动重连。无认证的 Broker 可以把本机头文件里的 MQTT 账号和密码留空。

在 **115200 baud、8N1** 的 UART0 串口里发送命令并按回车：

| 命令 | 操作 |
| --- | --- |
| `wifi status` | 查看 Wi-Fi 配置、连接状态和当前 IPv4 |
| `mqtt ip` | 查看当前 Broker IPv4 |
| `mqtt ip <IPv4>` | 保存新的 Broker IPv4 到 NVS，并重新连接 1883 端口 |

收到 `MQTT broker IP saved:` 后可重启，再用 `mqtt ip` 确认地址保留。在 App 输入同一个服务器 IP。有认证时，在 App 使用同一组 Broker 账号和密码。等设备日志出现 `MQTT ready on sm01`，打开卧室页查看温度、湿度和照度。

卧室开关也走 `sm01`。设备核对房屋编号 `01`、`commandType` 为 `"mode"`、`device` 为 `"卧室的灯"`，用 `switch` 的 `"on"` 或 `"off"` 设置板载 GPIO32 LED 的手动状态。上电默认熄灭。

```json
{"houseNumber":"01","commandType":"mode","device":"卧室的灯","switch":"on","color":"","mode":""}
```

自动开灯也走 `sm01`。用 `device: "低亮度自动开灯"` 和 `switch: "on"` 启用，`"off"` 停用。启用后 ESP32 每次读取 BH1750 都检查照度，低于 20 lx 点亮，达到或超过 20 lx 熄灭。读取失败时保持灯的状态，等到下一次有效读数再判断。停用自动模式后恢复最后一次手动开关状态。

执行自动模式开关或收到 `data` 查询时，设备在 `smr01` 的环境 JSON 中带上 `"bedAutoLight":"on"` 或 `"bedAutoLight":"off"`。这个字段表示模式开关，自动模式上电默认关闭。传感器还没有完整读数时，温度、湿度和照度发空字符串。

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
│   ├── house_mqtt             Wi-Fi, MQTT and saved broker settings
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
