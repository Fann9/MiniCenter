# MiniCenter LCD 测试

目标芯片为 ESP32。固件保留 UART0 串口回显，并每秒将 LCD 全屏切换为红、绿、蓝之一。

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
2. 上电后观察 LCD 是否依次全屏显示红、绿、蓝，每色约 1 秒，三秒一轮。确认四边都填满，颜色均匀。串口应依次显示 `frame sent: red`、`frame sent: green`、`frame sent: blue`。
3. 仅背光亮时检查排线方向、IM1/IM2、RESX、RDX，并确认 WRX 有写脉冲。串口日志表示 ESP32 已发送画面。画面有边带或颜色不匹配时，先核对 DB0～DB7，再核对代码中的列偏移、RGB/BGR 和反色设置。

`main` 调用 [LCD 测试组件](components/lcd/lcd_color_test.c)。组件使用 ESP-IDF 的 i80 和 ST7789 驱动，按 8 行一块发送 RGB565。列偏移 35、行偏移 0、RGB 顺序和开启反色参考了同分辨率并口实例，实际颜色和四边覆盖需上板确认。[金逸晨模组](https://goldenmorninglcd.com/tft-display/1.9-inch-170x320-st7789p3-t190x7-c30-01/) · [Sitronix ST7789P3 手册](https://cdn.nextion.tech/wp-content/uploads/2025/12/ST7789P3_SPEC_V1.0.pdf) · [LILYGO 并口实例](https://github.com/Xinyuan-LilyGO/T-Display-S3/blob/main/examples/Arduino_GFXDemo/Arduino_GFXDemo.ino)
