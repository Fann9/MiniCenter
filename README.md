| Supported target | ESP32 |
| ---------------- | ----- |

# MiniCenter Firmware

Reads temperature and humidity from the AHT20 and illuminance from the
BH1750FVI-TR on one I²C bus at 3 Hz. UART0 uses 115200 baud, 8N1, to report
Wi-Fi status and echo input lines. The LCD shows the live environment readings.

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
| `speak` | 播报最近一次采样的有效环境数据 |
| `music` | 播放一遍内置的音乐片段 |
| `volume <0-100>` | 实时设置语音和音乐的音量，`0` 为静音 |
| `weather` | 查询福建福州从今天起三天的逐日天气预报 |

收到 `MQTT broker IP saved:` 后可重启，再用 `mqtt ip` 确认地址保留。在 App 输入同一个服务器 IP。有认证时，在 App 使用同一组 Broker 账号和密码。等设备日志出现 `MQTT ready on sm01`，打开卧室页查看温度、湿度和照度。

卧室开关也走 `sm01`。设备核对房屋编号 `01`、`commandType` 为 `"mode"`、`device` 为 `"卧室的灯"`，用 `switch` 的 `"on"` 或 `"off"` 设置板载 GPIO32 LED 的手动状态。上电默认熄灭。

```json
{"houseNumber":"01","commandType":"mode","device":"卧室的灯","switch":"on","color":"","mode":""}
```

自动开灯也走 `sm01`。用 `device: "低亮度自动开灯"` 和 `switch: "on"` 启用，`"off"` 停用。启用后 ESP32 每次读取 BH1750 都检查照度，低于 20 lx 点亮。达到或超过 20 lx 或读取失败时，保持当前灯态。停用自动模式后恢复最后一次手动开关状态。

自动模式上电默认关闭。手动和自动开关指令只更新设备端状态。环境数据仍按原频率上报，收到 `data` 时立即回复。传感器还没有完整读数时，温度、湿度和照度发空字符串。

## LCD 奶蛙页和传感器曲线

屏幕为金逸晨 T190X7-C30-01，170 × 320，30 针排线。代码按商品资料的 8 位 8080 接法和项目原理图 LCD 页配置。

| LCD 信号 | FPC 脚 | 项目接法 |
| --- | --- | --- |
| IM2、IM1 | 3、4 | 接地，选 8 位 8080 |
| RESX | 5 | ESP32 EN，固件使用软件复位 |
| CSX | 6 | 接地 |
| DCX、WRX | 7、8 | GPIO26、GPIO18 |
| RDX | 9 | 10 kΩ 上拉到 3V3 |
| DB0～DB7 | 11～18 | GPIO23、27、25、2、12、33、5、15 |

项目使用 `sdkconfig.voice.defaults` 启用 LVGL 曲线组件，并通过 `partitions_voice.csv` 为应用和音频各分配 2 MiB。使用 `idf.py flash` 会同时写入分区表、固件和音频资源。

上电后，320 × 170 横屏先显示福建理工大学开屏图。单击任一板载按键进入天气页，并启动天气查询。奶蛙页显示最新的温度、相对湿度和照度。温湿度保留一位小数，照度显示整数。对应传感器暂无有效数据时显示 `--`。

主页面按奶蛙页、天气预报、控制、GIF 动画的顺序循环。在奶蛙页双击 SW3（GPIO34）进入温度曲线。曲线子页按温度、湿度、光照度循环，双击 SW2（GPIO0）返回奶蛙页。单击 SW2 翻下一页，单击 SW3 翻上一页。

在控制页单击 SW3 返回天气页，单击 SW2 前往 GIF 页。长按任一键切换灯光和电机，每次长按只切换一次。双击 SW3 进入选中的子页。子页单击选择操作，双击 SW3 执行，双击 SW2 返回控制页。灯光子页显示 GPIO32 的当前灯态和模式。确认开灯或关灯会切回手动模式，低照度自动开灯仍可通过 MQTT 启用。

电机子页每次进入时选中「停止」。确认正转或反转运行 1 秒，到时、确认停止或退出子页时将 DRV8212 的 GPIO16／GPIO17 两输入置低，进入滑行。运行期间和停止后的 100 ms 内，新的点动请求会被丢弃。页上显示的是驱动输出状态。

曲线的横轴为最近 60 秒，纵轴根据窗口内的读数缩放，单位分别为 °C、% 和 lx。曲线每秒从传感器快照记录一点，切页时继续记录。无效或未更新的读数在曲线上留空，重启后重新积累历史。

GIF 页左侧显示白底文字，右侧循环播放 `IMG_6881.gif` 的 128 × 122 适配版，保留全部 83 帧和每帧 100 ms 的间隔。动画等比放大并裁切以填满右栏，退出该页释放解码内存。首次烧录使用 `idf.py flash`，将动画写入 `lcd_anim` 分区。本机已有的 `sdkconfig.voice` 需要启用 `CONFIG_LV_USE_GIF`。

在 GIF 页双击 SW3（GPIO34）进入音量页。单击 SW3 翻上一页，单击 SW2（GPIO0）翻下一页，在音量页和播放选择页之间循环。两个子页都可双击 SW2 返回 GIF 页。

在播放选择页，长按 SW3 向上选一项，长按 SW2 向下选一项。双击 SW3 播放居中显示的「语音播报」或「春日影」。

在音量页，按住 SW3 减小音量，按住 SW2 增大音量。约 1 秒后开始调整，继续按住时每 200 ms 调整 5 个百分点，松手停止。音量条显示音乐和语音共用的音量，也会反映串口 `volume` 的调整。

[LCD 组件](components/lcd/lcd_environment.c) 使用 LVGL 9.4 绘制实时数值和曲线。奶蛙底图以小端 RGB565 嵌入固件，LCD 通过 ST7789 的 8080 并口分块刷新。[金逸晨模组](https://goldenmorninglcd.com/tft-display/1.9-inch-170x320-st7789p3-t190x7-c30-01/) · [Sitronix ST7789P3 手册](https://cdn.nextion.tech/wp-content/uploads/2025/12/ST7789P3_SPEC_V1.0.pdf)

## 板载按键测试

按键从 [MultiButton 1.1.1](https://github.com/0x1abin/MultiButton/tree/584881892f244a43a7c56ce005618b9d981ec10b) 移植。原理图中的 SW2 接 GPIO0，SW3 接 GPIO34。两路使用板上的 10 kΩ 上拉，按下为低电平。GPIO0 还用于自动下载和启动模式选择，正常启动时请先松开 SW2。

板载按键每 5 ms 采样一次。单击或双击在约 300 ms 的等待窗口结束后报告，持续按住约 1 秒时报告一次长按。115200 baud 串口日志包含按键编号、GPIO 和事件名，例如 `SW2 GPIO0 single_click`、`SW3 GPIO34 double_click` 或 `SW3 GPIO34 long_press`。单击切页，GPIO34 双击确定，GPIO0 双击返回。音量子页用按住事件连续调节音量。

## MX-02P 蓝牙连接

当前固件暂时停用 MX-02P 组件。以下是启用时的接线和行为。

上电后，独立任务通过 UART1（115200 baud、8N1，ESP32 TX GPIO4、RX GPIO35）连接 MiniLight（`0C:3D:5E:C3:BE:CD`）。任务检查模块的服务 `FFF0` 和写特征 `FFF2`，按扫描回包的地址类型连接。扫描未返回目标时，按已知 MAC 直连，优先使用实测通过的地址类型 `0`。

连接成功后，任务先同步 GPIO32 的当前灯态，随后在手动开关或低亮度模式改变灯态时发送对应的二进制帧。开灯为 `EE 60 F5 C3 86 FF`，关灯为 `EE 60 00 00 00 FF`。

连接失败、收到断线通知或串口发送失败时，固件暂停蓝牙发送，GPIO32 继续响应卧室灯指令。要再次尝试连接，在 UART0 串口以 115200 baud 发送 `ble` 并按回车。连接恢复后会同步最新灯态。

## 天气预报

在本机的 `components/weather/weather_local_config.h` 中填写心知天气产品的 API 密钥。Git 会忽略这个文件。

```c
#define WEATHER_PUBLIC_KEY "your-public-key"
#define WEATHER_PRIVATE_KEY "your-private-key"
// 可选，用城市 V3 ID 或省市组合名称覆盖默认地点
#define WEATHER_LOCATION "福建福州"
// 可选，支持 1 到 15 天，实际天数取决于套餐
#define WEATHER_DAYS 3
```

ESP32 连上 Wi-Fi 后，在 115200 波特率的串口发送 `weather` 并按回车。首次查询先通过 SNTP 校时，再通过 HTTPS 发送签名请求。串口打印数据来源、日期、白天和夜间天气、最低和最高温度。API 拒绝请求时会输出 HTTP 状态和心知状态码。

LCD 天气页显示福州天气。进入页面后，独立任务获取实时气温、天气和今天起三天的最高温及最低温。完整数据每 30 分钟刷新一次，校时后数据不完整时每分钟重试。已取得的预报按福州当地日期对应到今天、明天和后天。页眉使用 SNTP 校准的北京时间，每分钟更新 `HH:MM`。天气图标由 Noto Color Emoji 渲染，出现雾时使用云图标并标注“雾”。实时气温使用 Montserrat Bold 的数字字形。[字体授权](components/lcd/Montserrat-OFL.txt)

## 离线语音和音乐

在 115200 波特率的串口发送 `speak` 并按回车，ESP32 拼接语音片段，依次播报当前温度、相对湿度和照度。温度和湿度保留一位小数，照度四舍五入到整数。播报使用同一次采样的快照，并跳过暂无有效读数的传感器。

音频任务通过 I2S1 向 MAX98357A 发送 16 kHz、16 位 Philips I²S 音频。GPIO14 是 BCLK，GPIO13 是 LRCLK，GPIO19 是音频数据。扬声器的两根线分别接 `OUTP` 和 `OUTN`。

发送 `music` 并按回车会播放约 16.1 秒的内置音轨。语音和音乐共用一个音频任务，按请求顺序播放。

发送 `volume 50` 并按回车可将音量调到 50%，播放中也可以调整。每次上电或重启时，音量恢复为 25%。

`components/iis/voice` 存放 22 段语音和一段音乐，格式为小端、16 位、16 kHz 单声道 PCM。构建时将它们打包为 `voice.bin`，使用 `idf.py flash` 会同时烧录分区表、应用和音频分区。项目使用本机 `sdkconfig.voice` 和 `partitions_voice.csv`，应用和音频分区各为 2 MiB。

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
│   ├── ble                    MX-02P connection to MiniLight
│   ├── board_buttons          MultiButton and board GPIO inputs
│   ├── house_mqtt             Wi-Fi, MQTT and saved broker settings
│   ├── iis                    Offline speech and music on I2S1 with MAX98357A
│   ├── lcd                    ST7789 and LVGL dashboard
│   ├── status_led             GPIO32 LED driver
│   └── weather                Signed daily forecast requests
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
