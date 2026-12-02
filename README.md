# MiniCenter 板载功放测试

ESP32 通过 I²S 向板载 MAX98357AETE+T 发送测试音。UART0 保留 115200 baud 串口回显。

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

## 接线与信号

| ESP32 GPIO | MAX98357A 引脚 | 信号 |
| --- | --- | --- |
| GPIO14 | 16 | BCLK，约 1.536 MHz |
| GPIO13 | 14 | LRCLK，48 kHz |
| GPIO19 | 1 | DIN，ESP32 输出音频数据 |

功放使用板载 5 V 供电，与 ESP32 共地。8 Ω / 2 W 扬声器的两根线分别接 `OUTP` 和 `OUTN`，两端都应与 GND 隔离。AUDIO 页的 `GAIN_SLOT` 直连 VDD，对应 6 dB 增益。`SD_MODE` 由板上电阻设定。固件将相同的单声道样本写到两个 I²S 时隙，适配左声道、右声道或左右平均输出。

`main` 调用 [I²S 测试组件](components/iis/iis_audio_test.c)。ESP32 作为 I²S 主机，以 Philips 标准格式发送 48 kHz、16 位、双时隙 PCM，提供 BCLK 和 LRCLK。MAX98357A 无需 MCLK 或 I²C 配置。[Analog Devices 功放手册](https://www.analog.com/media/en/technical-documentation/data-sheets/max98357a-max98357b.pdf) · [ESP-IDF I²S 文档](https://docs.espressif.com/projects/esp-idf/en/v6.0/esp32/api-reference/peripherals/i2s.html)

## 上板测试

1. 接好扬声器后编译并烧录，打开 115200 baud 串口监视器。启动后应看到 `I2S ready`。
2. 检查扬声器是否循环播放低音 400 Hz 和高音 800 Hz。每个音持续 300 ms，中间停 150 ms，一轮后停 750 ms。串口会在每轮输出 `playing 400 Hz then 800 Hz`。
3. 有日志但扬声器无声时，先确认功放有 5 V 供电、`SD_MODE` 已使能，并检查扬声器是否接在 `OUTP` 与 `OUTN` 之间。用逻辑分析仪核对 BCLK、LRCLK 的频率及 DIN 在发声段是否有数据。串口日志可用于确认 I²S 驱动状态，声音仍需在板上确认。
