# MiniCenter BLE 透传测试

ESP32 通过 UART1 控制板载 MX-02P，由模块连接 MiniLight 并发送一条开灯指令。UART0 保留 115200 baud 回显和测试日志。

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

## 接线与目标

| ESP32 | MX-02P | 用途 |
| --- | --- | --- |
| GPIO4 | 8 脚 RX | ESP32 发送 AT 命令和开灯帧 |
| GPIO35 | 9 脚 TX | ESP32 接收模块回读 |
| 3V3、GND | 10 脚 VCC、2 / 11 脚 GND | 模块供电、共地 |
| GND | 16 脚 BRTS | 让模块保持可收发 |

UART1 使用模块出厂设置 115200 baud、8N1。按当前 BLE 页，5 脚 CDS 悬空。上板先用 `AT+VER?` 检查模块能否识别 AT。手册明确 CDS 为高电平时可识别 AT 和透传数据。若 UART 接线和波特率都正确但仍无 AT 回读，测量 CDS，必要时临时通过 10 kΩ 上拉到 3V3 后复测。

测试灯板的 BLE 广播名是 `xixi_kanbudaow`，MAC 为 `0C:3D:5E:C3:BE:CD`，GATT 服务为 `0xFFF0`，写特征为 `0xFFF2`。在 D 盘 `BLE_UART_TEST0` 版本里，`EE 05 FF FF FF FF` 将 5 颗灯珠设成全白。

## 上板验证

1. 断开手机与 MiniLight 的现有连接。给两块板重新上电，打开 MiniCenter 的 115200 baud 串口监视器。每次复测都重新给 MiniCenter 上电，让 ESP32 和 MX-02P 一起重启。
2. 检查日志里的 `+VER:`、`+UUIDS:` 和 `+UUIDW:`。程序在 `AT+SCAN=1` 的返回结果中按 MAC 匹配灯板，再使用同一行里的地址类型连接。`AT scan reply` 显示扫描回包，`Scan complete` 显示解析到的设备记录数。如果扫描结束仍未返回灯板地址，程序会按已知 MAC 以类型 `0` 直连，收到模块明确的 `+CONNECT TIMEOUT` 后再试类型 `1`。
3. 连接确认后，程序通过串口一次写入 `EE 05 FF FF FF FF` 六个字节。只有 AT 命令带 `\r\n`，开灯帧按原始二进制发出。看到 `UART sent` 后，以 MiniLight 的 5 颗灯珠全白作为验收结果。这个灯控命令没有应用层回包，串口没有额外回读是正常情况。

测试由 `main` 调用，实现在 [components/ble/ble_test.c](components/ble/ble_test.c)。AT 回包格式和引脚定义参见项目资料中的《MX-02P（一主四从）规格书 V0.0.3》。
