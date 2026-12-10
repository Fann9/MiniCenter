| Supported target | ESP32 |
| ---------------- | ----- |

# MiniCenter Bluetooth Speaker

Reads temperature and humidity from the AHT20 and illuminance from the
BH1750FVI-TR on one I²C bus at 3 Hz. UART0 uses 115200 baud, 8N1, to report
diagnostics and echo input lines. Bluetooth media audio plays through the board's MAX98357A amplifier.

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
generated `sdkconfig.speaker` and any local `sdkconfig.defaults`. Set your local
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

The serial monitor reports Bluetooth connection and playback events. To enable FireWater output, select
**Component config → MiniCenter → Print sensor values over UART (FireWater)**
in `idf.py menuconfig` and rebuild.

In VOFA+, select the serial port, set it to 115200 baud, 8N1, and select the
**FireWater** data engine. Bind `ch0` to temperature (°C), `ch1` to relative
humidity (%RH), and `ch2` to illuminance (lx). Each complete sample produces
one comma-separated frame ending in `\r\n`. [VOFA+ FireWater format](https://vofa.plus/docs/learning/dataengines/firewater/)

```text
sensors:24.60,51.20,125.00
```

The sensor task polls AHT20 at 1 Hz and BH1750 at 3 Hz. FireWater uses the
latest valid readings and omits frames while either sensor reports an error.
Startup and read errors appear as text diagnostics. Cover
the BH1750 and verify that `ch2` drops. To check UART echo, send a text line
such as `ping` followed by a newline.


## 蓝牙音响

首次烧录使用 `idf.py -p PORT flash monitor`，同时写入应用、分区表和离线语音资源。115200 波特率的串口出现 `Ready: pair with MiniCenter Speaker` 后，在手机或电脑的系统蓝牙设置中连接 **MiniCenter Speaker**，选为媒体音频输出，然后播放音乐。设备通过 ESP32 自带的经典蓝牙 A2DP 接收 SBC 音频。串口显示配对、连接和播放状态，以及协商后的采样率。

I2S1 的 GPIO14 是 BCLK，GPIO13 是 LRCLK，GPIO19 是音频数据。MAX98357A 通过 `OUTP` 和 `OUTN` 驱动扬声器。蓝牙播放时，I2S 时钟跟随协商后的采样率，左右声道混合成单声道输出。

音量上电默认为 25%。手机支持 AVRCP 绝对音量时，媒体音量键可直接调节板端音量。长按 SW3（GPIO34）减小音量，长按 SW2（GPIO0）增大音量。也可通过串口发送 `volume 50` 将音量设为 50%。GPIO0 同时用于启动模式选择，上电时先松开 SW2。

在 115200 波特率的串口输入以下命令并按回车。

| 命令 | 操作 |
| --- | --- |
| `volume <0-100>` | 调节音量 |
| `bt status` | 查看采样率、当前音量、接收的 PCM 字节数和送入 I2S 的帧数 |
| `bt metadata` | 查询手机当前发送的标题、歌手和专辑 |
| `time HH:MM` | 设置本次运行的 LCD 时钟 |
| `speak` | 蓝牙暂停时播报环境数据 |

播放开始前最多预缓冲 35 ms。音乐使用经典蓝牙，Wi-Fi 仅在校时时开启。

## Wi-Fi 校时

在 `components/wifi_clock/wifi_clock_local_config.h` 定义 `MINICENTER_WIFI_SSID` 和 `MINICENTER_WIFI_PASSWORD`。该文件已被 Git 忽略。启动约 3 秒后，低优先级任务开始第一次连接热点并通过 SNTP 校准系统时间。屏幕显示北京时间 `HH:MM`，首次校时前显示 `--:--`。

Wi-Fi 驱动只初始化一次。遇到认证、握手超时或未指定原因的断开，可复用当前 STA 在 5 秒后重试一次。其余失败停止 STA，等一分钟再试。校时成功后停止 STA，等一小时再校时。后续尝试会避开蓝牙音频播放。串口 `time HH:MM` 可手动设置这次开机期间的屏幕时钟。

## LCD 歌词

320 × 170 横屏上电显示「等待蓝牙连接」。在 iPhone 的网易云音乐设置中开启「锁屏歌词」后播放，播放器会高亮当前收到的歌词，换句时向上滚动。实时歌词播放期间每约 700 ms 一起查询标题、歌手和专辑。切歌时先保存候选歌名，再用同一组曲目信息的重复标题或紧随其后的署名确认。若错过歌名而直接收到署名，歌名显示 `--`。歌词暂缺时保留上次收到的内容。串口用同一 `query` 编号关联 `Track metadata` 原始字段和 `decision` 处理结果。确认新曲目且取得歌名和歌手后，顶部会显示切歌提示。底部进度和总时长使用手机通过 AVRCP 返回的数据。右上角显示 AHT20 的温湿度，首次读取前及读取失败时显示 `--`。

可在 `components/iis/voice/lyrics.lrc` 放入一首歌的 UTF-8 时间轴歌词。文件需要 `[ti:歌名]`，可附 `[ar:歌手]`，时间戳用 `[分:秒.百分秒]` 或毫秒格式，最多 256 条。歌名及已填写的歌手需与手机返回的曲目信息一致。手机提供播放进度时，播放器会同时显示带时间戳的当前句和下一句。加入或更换 LRC 后完整烧录一次以更新资源分区。

单击 SW2（GPIO0）切上一曲，单击 SW3（GPIO34）切下一曲，双击任意一个按键切换播放和暂停。长按调音量时，音量浮层会滑入并自动收起。手机支持 AVRCP 进度且发生明显跳转时，屏幕会提示跳转后的时间。

屏幕字库包含 GB2312 汉字、拉丁字符和日文假名，采用 Noto Sans CJK SC。字体授权见 [Noto Sans CJK OFL](components/lcd_lyrics/NotoSansCJK-OFL.txt)。

## 离线语音

蓝牙播放暂停时，可以在 115200 波特率的串口发送 `speak`。ESP32 拼接语音片段，播报最近一次采样的温度、湿度和照度。蓝牙开始播放时会优先使用 I2S1。

`components/iis/voice` 中的语音为小端、16 位、16 kHz 单声道 PCM，构建时打包为 `voice.bin`。应用分区为 3 MiB，语音分区为 2 MiB。升级旧版固件时完整烧录一次以更新分区表和语音资源。详见 [分区表](partitions_voice.csv)。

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
│   ├── board_buttons          MultiButton and board GPIO inputs
│   ├── bt_speaker             Classic Bluetooth A2DP sink
│   ├── iis                    Bluetooth and offline speech output over I2S1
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
