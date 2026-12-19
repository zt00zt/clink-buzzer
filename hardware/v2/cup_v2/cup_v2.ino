// Clink Buzzer 杯套 v2：杯子程式
// 板子：Seeed XIAO ESP32-C3 ＋ MPU6050（加速度計）＋ WS2812B 燈
// --------------------------------------------------------------
// 每個杯子只要改「CUP_ID」那一行：
//   0 = Do  粉紅杯   1 = Mi  萊姆杯   2 = Sol 黃杯
//   3 = La  紅杯     4 = 高Do 藍杯
//
// 接著 USB 時，可以在序列埠監控視窗（115200）輸入：
//   t  假裝碰杯一次（測試用）
//   +  門檻調高（比較不敏感）
//   -  門檻調低（比較敏感）
// 門檻會記在板子裡，拔電也不會不見。

#include <Wire.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <Preferences.h>
#include <Adafruit_NeoPixel.h>

const int CUP_ID = 0;        // ★ 每個杯子改這裡：0、1、2、3、4

const uint8_t RGB[][3] = {{255, 95, 162}, {201, 238, 76}, {255, 201, 60}, {232, 64, 28}, {46, 81, 196}};
const char* NOTE[] = {"Do", "Mi", "Sol", "La", "Do+"};

const int LED_PIN = D2;      // WS2812B 的 DIN 接 D2
const int LED_COUNT = 1;     // 用燈條的話，改成燈的顆數
const int CHANNEL = 1;       // 所有杯子和接收端都用同一個頻道
const int MPU = 0x68;        // MPU6050 的位址（AD0 腳空著就是 0x68）

Adafruit_NeoPixel led(LED_COUNT, LED_PIN, NEO_GRB + NEO_KHZ800);
Preferences prefs;

uint8_t BROADCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
struct Msg { uint8_t cup; uint32_t seq; };
uint32_t seq = 0;
uint32_t lastHit = 0;
uint32_t lastRead = 0;
float threshold = 1.2;       // 碰杯門檻（g）：數字越大越不敏感
bool mpuOK = false;

void setColor(uint8_t r, uint8_t g, uint8_t b) {
  for (int i = 0; i < LED_COUNT; i++) led.setPixelColor(i, led.Color(r, g, b));
  led.show();
}
void idle() {  // 平常微微亮著杯子的顏色
  setColor(RGB[CUP_ID][0] / 8, RGB[CUP_ID][1] / 8, RGB[CUP_ID][2] / 8);
}

bool mpuBegin() {
  Wire.begin();                                   // XIAO ESP32-C3：SDA = D4、SCL = D5
  Wire.beginTransmission(MPU);
  Wire.write(0x6B); Wire.write(0x00);             // 叫醒 MPU6050
  if (Wire.endTransmission() != 0) return false;
  Wire.beginTransmission(MPU);
  Wire.write(0x1C); Wire.write(0x10);             // 量測範圍 ±8g
  Wire.endTransmission();
  return true;
}

bool readG(float &g) {                            // 讀出目前受力有幾個 g
  Wire.beginTransmission(MPU);
  Wire.write(0x3B);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(MPU, 6) != 6) return false;
  int16_t x = (Wire.read() << 8) | Wire.read();
  int16_t y = (Wire.read() << 8) | Wire.read();
  int16_t z = (Wire.read() << 8) | Wire.read();
  float fx = x / 4096.0, fy = y / 4096.0, fz = z / 4096.0;   // ±8g 時 4096 = 1g
  g = sqrtf(fx * fx + fy * fy + fz * fz);
  return true;
}

void sendClink(float impact) {
  Msg m = {(uint8_t)CUP_ID, ++seq};
  esp_now_send(BROADCAST, (uint8_t *)&m, sizeof(m));
  delay(4);
  esp_now_send(BROADCAST, (uint8_t *)&m, sizeof(m));   // 同一筆送兩次，現場訊號亂也比較不會漏
  setColor(255, 255, 255);                             // 白光閃一下
  delay(80);
  setColor(RGB[CUP_ID][0], RGB[CUP_ID][1], RGB[CUP_ID][2]);
  delay(250);
  idle();
  Serial.printf("CLINK sent  cup %d (%s)  #%lu  impact %.2fg\n", CUP_ID, NOTE[CUP_ID], (unsigned long)seq, impact);
}

void setup() {
  Serial.begin(115200);
  led.begin();
  led.setBrightness(120);
  prefs.begin("clink", false);
  threshold = prefs.getFloat("th", 1.2);

  mpuOK = mpuBegin();

  WiFi.mode(WIFI_STA);
  esp_wifi_set_channel(CHANNEL, WIFI_SECOND_CHAN_NONE);
  if (esp_now_init() != ESP_OK) {
    setColor(255, 0, 0);                             // 紅燈＝無線啟動失敗
    while (true) delay(1000);
  }
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, BROADCAST, 6);
  peer.channel = CHANNEL;
  peer.encrypt = false;
  esp_now_add_peer(&peer);

  idle();
  delay(1500);
  Serial.printf("Clink Buzzer cup %d (%s) ready. threshold %.1fg\n", CUP_ID, NOTE[CUP_ID], threshold);
  if (!mpuOK) Serial.println("找不到 MPU6050：檢查 SDA→D4、SCL→D5、VCC→3V3、GND→GND。還是可以輸入 t 測試。");
}

void loop() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 't') sendClink(0);
    if (c == '+' || c == '-') {
      threshold += (c == '+') ? 0.1 : -0.1;
      if (threshold < 0.3) threshold = 0.3;
      if (threshold > 6.0) threshold = 6.0;   // 量測上限 8g，太高會永遠不響
      prefs.putFloat("th", threshold);
      Serial.printf("threshold %.1fg\n", threshold);
    }
  }

  if (!mpuOK || millis() - lastRead < 2) return;   // 每 2 毫秒讀一次
  lastRead = millis();
  float g;
  if (!readG(g)) return;
  float impact = fabsf(g - 1.0f);                  // 扣掉地心引力
  if (impact > 0.4f && impact <= threshold && millis() - lastHit > 350) {
    Serial.printf("shake %.2fg (not enough)\n", impact);   // 調門檻時看這個
  }
  if (impact > threshold && millis() - lastHit > 350) {
    lastHit = millis();
    sendClink(impact);
  }
}
