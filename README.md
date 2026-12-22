# ESP32 Wi-Fi 2.4GHz Spectrum & Noise Analyzer

[![English](https://shields.io)](README.md)
[![Russian](https://shields.io)](README_RU.md)

A compact, portable Wi-Fi 2.4 GHz spectrum analyzer and packet sniffer built on the **ESP32-WROOM-32**. It monitors radio frequency congestion across channels 1–13 in real time, displays traffic/noise intensity as a bar chart on an OLED screen, lists nearby access points, and logs statistics to a MicroSD card.

## Features
* **Real-Time Channel Histogram:** Displays 13 vertical bars corresponding to 2.4 GHz Wi-Fi channels. Higher bars indicate heavier packet traffic and RF congestion on that frequency.
* **Access Point Scanner:** Press **OK** to view a scrollable list of all detected networks (SSID, Channel, and RSSI signal strength).
* **SD Card Data Logging:** Automatically logs uptime, total detected networks, busiest channel, and peak packet counts to `/wifi_spectrum.csv` every 10 seconds (if an SD card is inserted).
* **4-Button Navigation:** Simple, responsive UI controlled via tactile push buttons.

## Hardware & Wiring

| Component | Pin / Label | ESP32-WROOM-32 Pin | Notes |
| :--- | :--- | :--- | :--- |
| **OLED SSD1306 (128×64)** | VCC | `3V3` | 3.3V Power |
| | GND | `GND` | Ground |
| | SCL | `GPIO 22` | I2C Clock |
| | SDA | `GPIO 21` | I2C Data |
| **Push Buttons** | UP | `GPIO 27` | Connect other leg to `GND` |
| | DOWN | `GPIO 26` | Connect other leg to `GND` |
| | OK | `GPIO 33` | Connect other leg to `GND` |
| | BACK | `GPIO 32` | Connect other leg to `GND` |
| **MicroSD Card Module** | CS | `GPIO 15` | Custom HSPI |
| | MOSI | `GPIO 13` | Custom HSPI |
| | CLK | `GPIO 14` | Custom HSPI |
| | MISO | `GPIO 17` | Custom HSPI |
| | 3V3 / VCC | `3V3` | 3.3V Power |
| | GND | `GND` | Ground |

> **Note:** Buttons use internal pull-up resistors (`INPUT_PULLUP`). No external resistors are required—simply wire each button between its designated GPIO pin and `GND`.

## Controls
* **`OK` (GPIO 33):** Switch from the Spectrum Graph to the Detected Networks List.
* **`BACK` (GPIO 32):** Return to the Spectrum Graph screen.
* **`UP` (GPIO 27) / `DOWN` (GPIO 26):** Scroll through the list of detected Wi-Fi networks.

## Installation (Arduino IDE)
1. Install the **ESP32 board package** via the Arduino Boards Manager.
2. Select **ESP32 Dev Module** under *Tools → Board*.
3. Install the required libraries via *Sketch → Include Library → Manage Libraries*:
   * `Adafruit GFX Library`
   * `Adafruit SSD1306`
4. Open `WiFi_Noise_Analyzer.ino` and upload it to your ESP32.

## Disclaimer
This project is intended for educational purposes, network diagnostics, and wireless environment analysis. It operates passively in promiscuous mode and does not transmit deauthentication frames or interfere with wireless networks.
