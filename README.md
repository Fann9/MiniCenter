| Supported target | ESP32 |
| ---------------- | ----- |

# MiniCenter Firmware

Reads illuminance from the BH1750FVI-TR over I²C and reports it once per second.
UART0 uses 115200 baud, 8N1, and also echoes input lines.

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

Connect SDA to GPIO21 and SCL to GPIO22. Use 3.3 V for the sensor supply,
share ground with the ESP32, and ensure both bus lines are pulled up to 3.3 V.
The board ties ADDR low for the 7-bit address `0x23`. The firmware also tries
`0x5C` if `0x23` does not respond. [ROHM BH1750FVI datasheet, page 10](https://www.mouser.com/datasheet/2/348/bh1750fvi-e-186247.pdf#page=10)

Replace `PORT` with the board's serial port and run:

```bash
idf.py -p PORT flash monitor --monitor-baud 115200
```

After `BH1750 ready at 0x23`, expect readings such as `Illuminance: 125.00 lx`.
Cover the sensor and verify the reading drops. Type a line and press Enter to
check UART echo.


## Example folder contents

[hello_world_main.c](main/hello_world_main.c) configures the board's I²C bus,
schedules readings, and handles serial output. The reusable
[BH1750 component](components/bh1750) provides `bh1750_init()` to attach to an
existing I²C bus and `bh1750_read()` to return the latest reading in lux.

ESP-IDF projects are built using CMake. The project build configuration is contained in `CMakeLists.txt` files that provide set of directives and instructions describing the project's source files and targets (executable, library, or both).

Below is short explanation of remaining files in the project folder.

```
├── CMakeLists.txt
├── components
│   └── bh1750                 BH1750 I²C driver
├── pytest_hello_world.py      Hardware test for periodic illuminance output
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
