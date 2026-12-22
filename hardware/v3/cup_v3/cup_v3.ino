// Clink Buzzer 杯套 v3：杯子程式（依技術審查修正）
// 板子：Seeed XIAO ESP32-C3 ＋ MPU6050（加速度計）＋ WS2812B 燈
// --------------------------------------------------------------
// v3 改了什麼：
//   1. 完全不用 delay()：感測、無線、燈號各自用 millis() 計時，連續碰杯不會漏。
//   2. 分辨「碰杯」和「放桌」：碰杯是從側面撞（杯身水平方向），
//      放到桌上是從底部撞（沿著杯子的直立方向）。側向比例太低就不送。
//   3. 送出衝擊強度和側向比例，接收端用 60 毫秒配對（v2 是網頁 0.2 秒）。
//   4. 序列埠輸入 l 開始／停止記錄，每個事件印一行 CSV，拿來算辨識率。
//   5. (12/22) 修正：喝飲料、杯子傾斜時不會一直誤響（重力方向跟著傾斜更新）。
//
// 每個杯子只要改「CUP_ID」那一行：
//   0 = Do  粉紅杯   1 = Mi  萊姆杯   2 = Sol 黃杯
//   3 = La  紅杯     4 = 高Do 藍杯
//
// 序列埠監控視窗（115200）可以輸入：
//   t  假裝碰杯一次（測試用）
//   +  -  衝擊門檻調高／調低（每次 0.1g）
//   ]  [  側向門檻調高／調低（每次 0.05）
//   l  開始／停止 CSV 記錄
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
const int LED_COUNT = 1;
const int CHANNEL = 1;       // 所有杯子和接收端都用同一個頻道
const int MPU = 0x68;

const uint32_t READ_MS = 2;      // 每 2ms 讀一次（約 500 次／秒）
const uint32_t PEAK_MS = 12;     // 超過門檻後再看 12ms，抓最大的那一下
const uint32_t REFRACT_MS = 300; // 一次碰杯後 0.3 秒內不重複觸發
const uint32_t RESEND_MS = 4;    // 同一筆隔 4ms 再送一次

float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

Adafruit_NeoPixel led(LED_COUNT, LED_PIN, NEO_GRB + NEO_KHZ800);
Preferences prefs;

uint8_t BROADCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
struct Msg { uint8_t cup; uint32_t seq; uint8_t peak10; uint8_t lat100; };

float threshold = 1.2;       // 衝擊門檻（g）
float latMin = 0.55;         // 側向比例門檻（0～1）：越大越不會把放桌算進去
bool mpuOK = false, logging = false;

// 重力方向（平常慢慢更新），用來知道哪個方向是「杯子直立」
float gx = 0, gy = 0, gz = 1;

// 狀態
uint32_t seq = 0, lastRead = 0, lastHit = 0;
bool peaking = false; uint32_t peakStart = 0;
float pkMag = 0, pkX = 0, pkY = 0, pkZ = 0;
bool resendDue = false; uint32_t resendAt = 0; Msg pending;
int ledPhase = 0; uint32_t ledAt = 0;   // 0 平常 1 白光 2 杯色

void setColor(uint8_t r, uint8_t g, uint8_t b) {
  for (int i = 0; i < LED_COUNT; i++) led.setPixelColor(i, led.Color(r, g, b));
  led.show();
}
void idle() { setColor(RGB[CUP_ID][0] / 8, RGB[CUP_ID][1] / 8, RGB[CUP_ID][2] / 8); }

bool mpuBegin() {
  Wire.begin();                                   // SDA = D4、SCL = D5
  Wire.setClock(400000);
  Wire.beginTransmission(MPU); Wire.write(0x6B); Wire.write(0x00);
  if (Wire.endTransmission() != 0) return false;
  Wire.beginTransmission(MPU); Wire.write(0x1C); Wire.write(0x10); Wire.endTransmission();  // ±8g
  Wire.beginTransmission(MPU); Wire.write(0x1A); Wire.write(0x01); Wire.endTransmission();  // 內建濾波 184Hz
  return true;
}

bool readXYZ(float &x, float &y, float &z) {
  Wire.beginTransmission(MPU); Wire.write(0x3B);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(MPU, 6) != 6) return false;
  int16_t rx = (Wire.read() << 8) | Wire.read();
  int16_t ry = (Wire.read() << 8) | Wire.read();
  int16_t rz = (Wire.read() << 8) | Wire.read();
  x = rx / 4096.0; y = ry / 4096.0; z = rz / 4096.0;   // ±8g 時 4096 = 1g
  return true;
}

void startFlash() { setColor(255, 255, 255); ledPhase = 1; ledAt = millis(); }

void updateLed() {                                 // 燈號自己計時，不卡住感測
  if (ledPhase == 1 && millis() - ledAt > 80) { setColor(RGB[CUP_ID][0], RGB[CUP_ID][1], RGB[CUP_ID][2]); ledPhase = 2; ledAt = millis(); }
  else if (ledPhase == 2 && millis() - ledAt > 250) { idle(); ledPhase = 0; }
}

void sendClink(float peak, float lat) {
  pending = {(uint8_t)CUP_ID, ++seq, (uint8_t)clampf(peak * 10, 0, 255), (uint8_t)clampf(lat * 100, 0, 100)};
  esp_now_send(BROADCAST, (uint8_t *)&pending, sizeof(pending));
  resendDue = true; resendAt = millis() + RESEND_MS;   // 第二次交給 loop 送
  startFlash();
}

void logEvent(float peak, float lat, const char* decision) {
  if (logging) Serial.printf("EV,%lu,%d,%.2f,%.2f,%s\n", (unsigned long)millis(), CUP_ID, peak, lat, decision);
  else Serial.printf("%s  cup %d (%s)  peak %.2fg  side %.2f\n", decision, CUP_ID, NOTE[CUP_ID], peak, lat);
}

void finishPeak() {
  peaking = false;
  lastHit = millis();
  // 側向比例：衝擊方向和「杯子直立方向」垂直的部分占多少
  float gn = sqrtf(gx * gx + gy * gy + gz * gz); if (gn < 0.1) gn = 1;
  float ux = gx / gn, uy = gy / gn, uz = gz / gn;
  float along = pkX * ux + pkY * uy + pkZ * uz;
  float lat = sqrtf(fmaxf(0, pkMag * pkMag - along * along)) / fmaxf(pkMag, 0.01);
  if (lat >= latMin) { sendClink(pkMag, lat); logEvent(pkMag, lat, "CLINK"); }
  else logEvent(pkMag, lat, "VERTICAL");          // 多半是放到桌上，不送
}

void handleSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 't') { sendClink(threshold + 0.5, 1.0); logEvent(threshold + 0.5, 1.0, "TEST"); }
    if (c == '+' || c == '-') {
      threshold = clampf(threshold + ((c == '+') ? 0.1f : -0.1f), 0.3f, 6.0f);
      prefs.putFloat("th", threshold); Serial.printf("threshold %.1fg\n", threshold);
    }
    if (c == ']' || c == '[') {
      latMin = clampf(latMin + ((c == ']') ? 0.05f : -0.05f), 0.0f, 0.95f);
      prefs.putFloat("lat", latMin); Serial.printf("side threshold %.2f\n", latMin);
    }
    if (c == 'l') {
      logging = !logging;
      if (logging) Serial.println("type,ms,cup,peak_g,side,decision");
      else Serial.println("log off");
    }
  }
}

void setup() {
  Serial.begin(115200);
  led.begin(); led.setBrightness(120);
  prefs.begin("clink", false);
  threshold = prefs.getFloat("th", 1.2);
  latMin = prefs.getFloat("lat", 0.55);

  mpuOK = mpuBegin();
  if (mpuOK) { float x, y, z; if (readXYZ(x, y, z)) { gx = x; gy = y; gz = z; } }

  WiFi.mode(WIFI_STA);
  esp_wifi_set_channel(CHANNEL, WIFI_SECOND_CHAN_NONE);
  if (esp_now_init() != ESP_OK) { setColor(255, 0, 0); while (true) delay(1000); }   // 紅燈＝無線啟動失敗
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, BROADCAST, 6);
  peer.channel = CHANNEL; peer.encrypt = false;
  esp_now_add_peer(&peer);

  seq = esp_random() & 0xFFFFFF;                  // 重開機後編號不會跟上次重複
  idle();
  Serial.printf("Clink Buzzer v3 cup %d (%s) ready. threshold %.1fg  side %.2f\n", CUP_ID, NOTE[CUP_ID], threshold, latMin);
  if (!mpuOK) Serial.println("找不到 MPU6050：檢查 SDA→D4、SCL→D5、VCC→3V3、GND→GND。還是可以輸入 t 測試。");
}

void loop() {
  handleSerial();
  updateLed();
  if (resendDue && (int32_t)(millis() - resendAt) >= 0) {   // 同一筆再送一次
    esp_now_send(BROADCAST, (uint8_t *)&pending, sizeof(pending));
    resendDue = false;
  }

  if (!mpuOK || millis() - lastRead < READ_MS) return;
  lastRead = millis();
  float x, y, z;
  if (!readXYZ(x, y, z)) return;

  float dx = x - gx, dy = y - gy, dz = z - gz;     // 扣掉重力，剩下的是晃動和撞擊
  float mag = sqrtf(dx * dx + dy * dy + dz * dz);

  float total = sqrtf(x * x + y * y + z * z);
  if (!peaking && fabsf(total - 1.0f) < 0.08f) {   // 沒在撞的時候，跟著杯子傾斜更新重力方向
    gx += (x - gx) * 0.02f; gy += (y - gy) * 0.02f; gz += (z - gz) * 0.02f;
  }

  if (peaking) {
    if (mag > pkMag) { pkMag = mag; pkX = dx; pkY = dy; pkZ = dz; }
    if (millis() - peakStart >= PEAK_MS) finishPeak();
    return;
  }
  if (mag > threshold && fabsf(total - 1.0f) > 0.15f && millis() - lastHit > REFRACT_MS) {
    peaking = true; peakStart = millis();
    pkMag = mag; pkX = dx; pkY = dy; pkZ = dz;
  }
}
