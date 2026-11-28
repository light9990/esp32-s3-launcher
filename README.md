# MMD Launcher for ESP32-S3

MMD Launcher is an experimental firmware launcher for ESP32-S3 boards with 16 MiB of flash. It keeps the launcher and two application slots in separate flash partitions. The OTG1 build uses USB serial to inspect the device and launch an application that is already installed in a slot. Press the board's reset button to return to the launcher.

## Version 1.1.0-otg1

- Report the firmware version, partition layout, microSD mount status, and application slots over USB serial.
- Launch either of two existing application slots of 5 MiB each.
- Retain the previous web panel and microSD file-manager code in the sketch. The OTG1 entry point disables Wi-Fi and does not start the web server.
- USB file transfer and installing applications through USB serial are outside the OTG1 command set.

## Hardware and build

- ESP32-S3 with **16 MiB of physical flash**. The development board uses an ESP32-S3-WROOM-1-N16R8 module.
- Arduino IDE with the Espressif Arduino-ESP32 board package. The development environment used core 3.3.12.
- A data-capable USB cable. For phone use, connect it to the board's native USB port with an OTG-capable host connection.
- An SPI microSD module is required to test card mounting.

Open `MMDLauncher/MMDLauncher.ino` in Arduino IDE. Keep the sketch folder intact, including the supplied `partitions.csv` and companion `bootloader.bin`. Select your ESP32-S3 board, set the flash size to **16 MB**, and enable **USB CDC On Boot** for native USB serial. Use **Verify** first to check the build with your board settings.

Slot launching requires the MMD partition layout and compatible custom bootloader. The bootloader is supplied as a prebuilt dependency. Its source is outside this archive. On a board already set up with MMD rc5 and its custom bootloader, the OTG1 app can be updated at the existing launcher partition (`0x10000`) using an app image built from this sketch. Use the app-only image for this update and keep the existing partitions and application slots intact. A fresh board needs the compatible layout, bootloader, and populated slots before it can launch applications. The launcher checks the flash layout and bootloader at startup and reports failures in `status`.

## USB serial commands

Open a serial terminal at **115200 baud** with LF line endings. On Android, select the USB device in a serial-terminal app and grant it access. Command responses start with `MMD ` followed by JSON.

| Command | Purpose |
| --- | --- |
| `status` | Report version, layout, microSD mount status, and slots. Cancels pending automatic launch. |
| `run 1` | Launch the valid image already installed in slot 1. |
| `run 2` | Launch the valid image already installed in slot 2. |
| `help` | List available commands. |

## microSD wiring

| SPI signal | ESP32-S3 GPIO |
| --- | --- |
| CS | 10 |
| SCK | 12 |
| MOSI | 11 |
| MISO | 13 |

The default SD clock is 10 MHz. A remount can retry at 4 MHz and 1 MHz. The serial log identifies the stage at which initialization failed.

## Network settings

`MMDLauncher/Config.h` contains example credentials for the inactive web panel. If you develop or build a variant that enables the panel, set your own access-point and administrator passwords locally before enabling Wi-Fi. Keep those values out of public commits. OTG1 does not require a Wi-Fi password to use the USB commands.
