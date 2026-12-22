/*
 * ESP32 Wi-Fi 2.4GHz Spectrum & Noise Analyzer
 * Board: ESP32-WROOM-32 (ESP32 Dev Module)
 * Display: OLED SSD1306 128x64 (I2C)
 * Storage: MicroSD Card Module (HSPI)
 */

#include <Wire.h>
#include <SPI.h>
#include <SD.h>
#include <WiFi.h>
#include "esp_wifi.h"
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <vector>

// --- ПИНЫ OLED SSD1306 (I2C) ---
#define OLED_SDA 21
#define OLED_SCL 22
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
#define SCREEN_ADDRESS 0x3C

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// --- ПИНЫ КНОПОК ---
#define BTN_UP    27
#define BTN_DOWN  26
#define BTN_OK    33
#define BTN_BACK  32

// --- ПИНЫ SD-КАРТЫ (Custom HSPI) ---
#define SD_CS   15
#define SD_MOSI 13
#define SD_CLK  14
#define SD_MISO 17

SPIClass spiSD(HSPI);
bool sdAvailable = false;

// --- ПАРАМЕТРЫ СКАНЕРА ---
#define MAX_CHANNELS 13
volatile uint32_t packetCount[MAX_CHANNELS + 1]; // Количество пакетов на канал
volatile int8_t peakRssi[MAX_CHANNELS + 1];      // Пиковый уровень сигнала на канале
uint8_t currentChannel = 1;

struct WiFiNetwork {
  String ssid;
  int32_t rssi;
  uint8_t channel;
  uint8_t bssid[6];
  unsigned long lastSeen;
};

std::vector<WiFiNetwork> networks;

// --- СОСТОЯНИЕ ИНТЕРФЕЙСА ---
enum ScreenMode {
  MODE_SPECTRUM, // Диаграмма шумов и пакетов
  MODE_NET_LIST  // Список всех найденных сетей
};

ScreenMode currentMode = MODE_SPECTRUM;
int selectedIndex = 0;

unsigned long lastChannelHop = 0;
unsigned long lastDisplayUpdate = 0;
unsigned long lastSdLog = 0;

// --- ОБРАБОТЧИК ПАКЕТОВ (PROMISCUOUS CALLBACK) ---
void IRAM_ATTR wifiPromiscuousCallback(void* buf, wifi_promiscuous_pkt_type_t type) {
  wifi_promiscuous_pkt_t* pkt = (wifi_promiscuous_pkt_t*)buf;
  uint8_t ch = pkt->rx_ctrl.channel;
  int8_t rssi = pkt->rx_ctrl.rssi;

  if (ch >= 1 && ch <= MAX_CHANNELS) {
    packetCount[ch]++;
    if (rssi > peakRssi[ch]) {
      peakRssi[ch] = rssi;
    }
  }

  // Парсим Beacon-фреймы (0x80) для получения списка сетей
  if (type == WIFI_PKT_MGMT) {
    uint8_t* payload = pkt->payload;
    if (payload[0] == 0x80) {
      uint8_t* bssid = payload + 16;
      uint8_t ssidLen = payload[37];

      String ssid = "";
      if (ssidLen > 0 && ssidLen <= 32) {
        for (int i = 0; i < ssidLen; i++) {
          char c = (char)payload[38 + i];
          if (c >= 32 && c <= 126) ssid += c;
        }
      }
      if (ssid.length() == 0) ssid = "<Hidden>";

      // Обновляем существующую сеть
      for (size_t i = 0; i < networks.size(); i++) {
        if (memcmp(networks[i].bssid, bssid, 6) == 0) {
          networks[i].rssi = rssi;
          networks[i].channel = ch;
          networks[i].lastSeen = millis();
          if (ssid != "<Hidden>") networks[i].ssid = ssid;
          return;
        }
      }

      // Добавляем новую сеть (лимит 45 сетей для стабильности ESP32)
      if (networks.size() < 45) {
        WiFiNetwork net;
        net.ssid = ssid;
        net.rssi = rssi;
        net.channel = ch;
        net.lastSeen = millis();
        memcpy(net.bssid, bssid, 6);
        networks.push_back(net);
      }
    }
  }
}

void setup() {
  Serial.begin(115200);

  // Настройка кнопок с внутренней подтяжкой к 3.3V
  pinMode(BTN_UP, INPUT_PULLUP);
  pinMode(BTN_DOWN, INPUT_PULLUP);
  pinMode(BTN_OK, INPUT_PULLUP);
  pinMode(BTN_BACK, INPUT_PULLUP);

  // Запуск I2C и OLED
  Wire.begin(OLED_SDA, OLED_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
    Serial.println(F("Ошибка: OLED SSD1306 не найден!"));
    while (true) delay(100);
  }

  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(10, 20);
  display.println(F("Wi-Fi Noise Monitor"));
  display.setCursor(10, 35);
  display.println(F("Starting radio..."));
  display.display();

  // Инициализация SD-карты
  spiSD.begin(SD_CLK, SD_MISO, SD_MOSI, SD_CS);
  if (SD.begin(SD_CS, spiSD)) {
    sdAvailable = true;
    File logFile = SD.open("/wifi_spectrum.csv", FILE_APPEND);
    if (logFile) {
      logFile.println("Uptime_ms,Total_Networks,Busiest_Ch,Peak_Packets");
      logFile.close();
    }
  }

  // Настройка Wi-Fi в режим мониторинга эфира
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(100);

  for (int i = 1; i <= MAX_CHANNELS; i++) {
    packetCount[i] = 0;
    peakRssi[i] = -100;
  }

  esp_wifi_set_promiscuous(true);
  esp_wifi_set_promiscuous_rx_cb(&wifiPromiscuousCallback);
  esp_wifi_set_channel(currentChannel, WIFI_SECOND_CHAN_NONE);
}

// --- ОБРАБОТКА КНОПОК ---
void readButtons() {
  static unsigned long lastDebounce = 0;
  if (millis() - lastDebounce < 180) return;

  if (digitalRead(BTN_OK) == LOW) {
    if (currentMode == MODE_SPECTRUM) {
      currentMode = MODE_NET_LIST;
      selectedIndex = 0;
    }
    lastDebounce = millis();
  } 
  else if (digitalRead(BTN_BACK) == LOW) {
    currentMode = MODE_SPECTRUM;
    lastDebounce = millis();
  } 
  else if (digitalRead(BTN_UP) == LOW && currentMode == MODE_NET_LIST) {
    if (selectedIndex > 0) selectedIndex--;
    lastDebounce = millis();
  } 
  else if (digitalRead(BTN_DOWN) == LOW && currentMode == MODE_NET_LIST) {
    if (selectedIndex < (int)networks.size() - 1) selectedIndex++;
    lastDebounce = millis();
  }
}

// --- ЭКРАН 1: ДИАГРАММА ШУМОВ И ПАКЕТОВ ПО КАНАЛАМ ---
void drawSpectrum() {
  display.clearDisplay();

  // Шапка экрана
  display.setCursor(0, 0);
  display.print("Nets:");
  display.print(networks.size());

  display.setCursor(50, 0);
  display.print("Ch:");
  display.print(currentChannel);

  if (sdAvailable) {
    display.setCursor(102, 0);
    display.print("[SD]");
  }

  // Вычисляем максимум для авто-масштабирования столбцов
  uint32_t maxPackets = 15;
  for (int i = 1; i <= MAX_CHANNELS; i++) {
    if (packetCount[i] > maxPackets) {
      maxPackets = packetCount[i];
    }
  }

  // Отрисовка 13 столбцов (1-13 каналы Wi-Fi)
  int baseLine = 54;
  int maxHeight = 42;

  for (int ch = 1; ch <= MAX_CHANNELS; ch++) {
    int x = (ch - 1) * 9 + 5;
    int height = 1;

    if (packetCount[ch] > 0) {
      height = map(packetCount[ch], 1, maxPackets, 3, maxHeight);
    }

    // Рисуем столбец (чем больше шума и пакетов — тем выше)
    display.fillRect(x, baseLine - height, 7, height, SSD1306_WHITE);

    // Подписи нечетных каналов внизу (1, 3, 5, 7, 9, 11, 13)
    if (ch % 2 != 0) {
      display.setCursor(x, 56);
      display.print(ch);
    }

    // Плавное затухание для живой анимации
    packetCount[ch] = (packetCount[ch] * 7) / 10;
  }

  display.display();
}

// --- ЭКРАН 2: СПИСОК ВСЕХ ОБНАРУЖЕННЫХ СЕТЕЙ ---
void drawNetworkList() {
  display.clearDisplay();
  display.setCursor(0, 0);
  display.print("Wi-Fi Nets (");
  display.print(networks.size());
  display.print(")");
  display.drawLine(0, 9, 128, 9, SSD1306_WHITE);

  if (networks.empty()) {
    display.setCursor(20, 30);
    display.print("Scanning air...");
  } else {
    int pageStart = (selectedIndex / 5) * 5;
    for (int i = 0; i < 5; i++) {
      int idx = pageStart + i;
      if (idx >= (int)networks.size()) break;

      int y = 12 + i * 10;
      display.setCursor(0, y);
      display.print(idx == selectedIndex ? ">" : " ");

      String name = networks[idx].ssid;
      if (name.length() > 11) name = name.substring(0, 11);
      display.print(name);

      display.setCursor(75, y);
      display.print("C");
      display.print(networks[idx].channel);

      display.setCursor(98, y);
      display.print(networks[idx].rssi);
    }
  }

  display.display();
}

// --- ЗАПИСЬ СТАТИСТИКИ НА SD-КАРТУ ---
void saveLogToSD() {
  if (!sdAvailable) return;

  uint8_t busiestCh = 1;
  uint32_t maxPkt = 0;
  for (int i = 1; i <= MAX_CHANNELS; i++) {
    if (packetCount[i] > maxPkt) {
      maxPkt = packetCount[i];
      busiestCh = i;
    }
  }

  File logFile = SD.open("/wifi_spectrum.csv", FILE_APPEND);
  if (logFile) {
    logFile.print(millis());
    logFile.print(",");
    logFile.print(networks.size());
    logFile.print(",");
    logFile.print(busiestCh);
    logFile.print(",");
    logFile.println(maxPkt);
    logFile.close();
  }
}

void loop() {
  readButtons();

  // Прыгаем по каналам 1-13 каждые 110 мс
  if (millis() - lastChannelHop > 110) {
    currentChannel++;
    if (currentChannel > MAX_CHANNELS) currentChannel = 1;
    esp_wifi_set_channel(currentChannel, WIFI_SECOND_CHAN_NONE);
    lastChannelHop = millis();
  }

  // Обновляем дисплей 5 раз в секунду
  if (millis() - lastDisplayUpdate > 200) {
    if (currentMode == MODE_SPECTRUM) {
      drawSpectrum();
    } else {
      drawNetworkList();
    }
    lastDisplayUpdate = millis();
  }

  // Сохраняем данные на SD каждые 10 секунд
  if (millis() - lastSdLog > 10000) {
    saveLogToSD();
    lastSdLog = millis();
  }
}
