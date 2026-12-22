#include <Wire.h>
#include <SPI.h>
#include <SD.h>
#include <WiFi.h>
#include "esp_wifi.h"
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <vector>

#define OLED_SDA 21
#define OLED_SCL 22
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
#define SCREEN_ADDRESS 0x3C

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

#define BTN_UP    27
#define BTN_DOWN  26
#define BTN_OK    33
#define BTN_BACK  32

#define SD_CS   15
#define SD_MOSI 13
#define SD_CLK  14
#define SD_MISO 17

SPIClass spiSD(HSPI);
bool sdAvailable = false;

#define MAX_CHANNELS 13
volatile uint32_t packetCount[MAX_CHANNELS + 1];
volatile int8_t peakRssi[MAX_CHANNELS + 1];
uint8_t currentChannel = 1;

struct WiFiNetwork {
  String ssid;
  int32_t rssi;
  uint8_t channel;
  uint8_t bssid[6];
  unsigned long lastSeen;
};

std::vector<WiFiNetwork> networks;

enum ScreenMode {
  MODE_SPECTRUM,
  MODE_NET_LIST
};

ScreenMode currentMode = MODE_SPECTRUM;
int selectedIndex = 0;

unsigned long lastChannelHop = 0;
unsigned long lastDisplayUpdate = 0;
unsigned long lastSdLog = 0;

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

      for (size_t i = 0; i < networks.size(); i++) {
        if (memcmp(networks[i].bssid, bssid, 6) == 0) {
          networks[i].rssi = rssi;
          networks[i].channel = ch;
          networks[i].lastSeen = millis();
          if (ssid != "<Hidden>") networks[i].ssid = ssid;
          return;
        }
      }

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

  pinMode(BTN_UP, INPUT_PULLUP);
  pinMode(BTN_DOWN, INPUT_PULLUP);
  pinMode(BTN_OK, INPUT_PULLUP);
  pinMode(BTN_BACK, INPUT_PULLUP);

  Wire.begin(OLED_SDA, OLED_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
    Serial.println(F("OLED SSD1306 not found"));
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

  spiSD.begin(SD_CLK, SD_MISO, SD_MOSI, SD_CS);
  if (SD.begin(SD_CS, spiSD)) {
    sdAvailable = true;
    File logFile = SD.open("/wifi_spectrum.csv", FILE_APPEND);
    if (logFile) {
      logFile.println("Uptime_ms,Total_Networks,Busiest_Ch,Peak_Packets");
      logFile.close();
    }
  }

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

void drawSpectrum() {
  display.clearDisplay();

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

  uint32_t maxPackets = 15;
  for (int i = 1; i <= MAX_CHANNELS; i++) {
    if (packetCount[i] > maxPackets) {
      maxPackets = packetCount[i];
    }
  }

  int baseLine = 54;
  int maxHeight = 42;

  for (int ch = 1; ch <= MAX_CHANNELS; ch++) {
    int x = (ch - 1) * 9 + 5;
    int height = 1;

    if (packetCount[ch] > 0) {
      height = map(packetCount[ch], 1, maxPackets, 3, maxHeight);
    }

    display.fillRect(x, baseLine - height, 7, height, SSD1306_WHITE);

    if (ch % 2 != 0) {
      display.setCursor(x, 56);
      display.print(ch);
    }

    packetCount[ch] = (packetCount[ch] * 7) / 10;
  }

  display.display();
}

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

  if (millis() - lastChannelHop > 110) {
    currentChannel++;
    if (currentChannel > MAX_CHANNELS) currentChannel = 1;
    esp_wifi_set_channel(currentChannel, WIFI_SECOND_CHAN_NONE);
    lastChannelHop = millis();
  }

  if (millis() - lastDisplayUpdate > 200) {
    if (currentMode == MODE_SPECTRUM) {
      drawSpectrum();
    } else {
      drawNetworkList();
    }
    lastDisplayUpdate = millis();
  }

  if (millis() - lastSdLog > 10000) {
    saveLogToSD();
    lastSdLog = millis();
  }
}
