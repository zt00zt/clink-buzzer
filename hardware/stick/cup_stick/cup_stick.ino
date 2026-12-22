// Clink Buzzer 杯子程式（M5StickS3，不用焊接）
// ★ 只要改下面這一行的數字，其他都不用動
//   0 = Do 粉紅   1 = Mi 萊姆   2 = Sol 黃   3 = La 紅   4 = 高Do 藍
const int CUP_ID = 0;

// 正面大按鈕：換靈敏度（數字越大越不容易響）
// 側邊小按鈕：假裝碰杯一次（測試用）

#include <M5Unified.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <Preferences.h>

const char* NOTE[] = {"Do", "Mi", "Sol", "La", "Do+"};
const uint8_t RGB[][3] = {{255, 95, 162}, {201, 238, 76}, {255, 201, 60}, {232, 64, 28}, {46, 81, 196}};
const int TONE_HZ[] = {523, 659, 784, 880, 1047};
const float LEVELS[] = {0.6, 0.9, 1.2, 1.6, 2.0, 2.6};   // 撞擊門檻（g）
const int LEVEL_COUNT = 6;
const float SIDE_MIN = 0.55;      // 側面撞才算碰杯，從杯底撞（放桌）不算
const int CHANNEL = 1;            // 杯子和接收端要一樣

uint8_t BROADCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
struct Msg { uint8_t cup; uint32_t seq; uint8_t peak10; uint8_t lat100; };

Preferences prefs;
M5Canvas canvas(&M5.Display);
int level = 2;
uint32_t seq = 0, lastHit = 0, peakStart = 0, resendAt = 0, flashUntil = 0;
bool peaking = false, resendDue = false, flashing = false;
Msg pending;
float gx = 0, gy = 0, gz = 1;     // 平常的重力方向
float pkMag = 0, pkX = 0, pkY = 0, pkZ = 0, lastPeak = 0;
const char* lastResult = "ready";

void draw() {
  uint16_t bg = flashing ? TFT_WHITE : M5.Display.color565(RGB[CUP_ID][0], RGB[CUP_ID][1], RGB[CUP_ID][2]);
  canvas.fillScreen(bg);
  canvas.setTextColor((flashing || CUP_ID <= 2) ? TFT_BLACK : TFT_WHITE);
  canvas.setTextDatum(middle_center);
  canvas.setTextSize(6);
  canvas.drawString(NOTE[CUP_ID], canvas.width() / 2, 62);
  canvas.setTextDatum(top_left);
  canvas.setTextSize(2);
  canvas.setCursor(6, 6);
  canvas.printf("CUP %d  >%.1fg", CUP_ID, LEVELS[level]);
  canvas.setCursor(6, 112);
  canvas.printf("%s %.1fg", lastResult, lastPeak);
  canvas.pushSprite(0, 0);
}

void sendClink(float peak, float side) {
  pending.cup = CUP_ID;
  pending.seq = ++seq;
  pending.peak10 = (uint8_t)constrain(peak * 10, 0.0f, 255.0f);
  pending.lat100 = (uint8_t)constrain(side * 100, 0.0f, 100.0f);
  esp_now_send(BROADCAST, (uint8_t*)&pending, sizeof(pending));
  resendDue = true; resendAt = millis() + 4;      // 同一筆再送一次，比較不會漏
  M5.Speaker.tone(TONE_HZ[CUP_ID], 120);
  flashing = true; flashUntil = millis() + 120;
}

void finishPeak() {
  peaking = false; lastHit = millis(); lastPeak = pkMag;
  float gn = sqrtf(gx * gx + gy * gy + gz * gz); if (gn < 0.1f) gn = 1;
  float along = (pkX * gx + pkY * gy + pkZ * gz) / gn;
  float side = sqrtf(fmaxf(0, pkMag * pkMag - along * along)) / fmaxf(pkMag, 0.01f);
  if (side >= SIDE_MIN) { lastResult = "CLINK"; sendClink(pkMag, side); }
  else lastResult = "TABLE";                      // 多半是放到桌上，不送
  Serial.printf("%s peak %.2fg side %.2f\n", lastResult, pkMag, side);
  draw();
}

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  Serial.begin(115200);
  M5.Display.setRotation(1);
  canvas.createSprite(M5.Display.width(), M5.Display.height());
  M5.Speaker.setVolume(120);
  prefs.begin("clink", false);
  level = constrain(prefs.getInt("level", 2), 0, LEVEL_COUNT - 1);

  WiFi.mode(WIFI_STA);
  esp_wifi_set_channel(CHANNEL, WIFI_SECOND_CHAN_NONE);
  if (esp_now_init() != ESP_OK) {
    M5.Display.fillScreen(TFT_RED);
    while (true) delay(1000);                     // 全紅沒有字 = 無線啟動失敗
  }
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, BROADCAST, 6);
  peer.channel = CHANNEL; peer.encrypt = false;
  esp_now_add_peer(&peer);
  seq = esp_random() & 0xFFFFFF;                  // 重開機後編號不會跟上次重複
  draw();
}

void loop() {
  M5.update();
  if (resendDue && (int32_t)(millis() - resendAt) >= 0) {
    esp_now_send(BROADCAST, (uint8_t*)&pending, sizeof(pending));
    resendDue = false;
  }
  if (flashing && (int32_t)(millis() - flashUntil) >= 0) { flashing = false; draw(); }
  if (M5.BtnA.wasPressed()) {
    level = (level + 1) % LEVEL_COUNT; prefs.putInt("level", level); draw();
    lastHit = millis();                           // 按按鈕的震動不算
  }
  if (M5.BtnB.wasPressed()) {
    lastResult = "TEST"; lastPeak = 0; lastHit = millis(); sendClink(2.0, 1.0); draw();
  }

  if (M5.Imu.update()) {
    auto d = M5.Imu.getImuData();
    float dx = d.accel.x - gx, dy = d.accel.y - gy, dz = d.accel.z - gz;
    float mag = sqrtf(dx * dx + dy * dy + dz * dz);
    float total = sqrtf(d.accel.x * d.accel.x + d.accel.y * d.accel.y + d.accel.z * d.accel.z);
    if (!peaking && fabsf(total - 1.0f) < 0.08f) {  // 沒在撞的時候，跟著更新重力方向
      gx += dx * 0.05f; gy += dy * 0.05f; gz += dz * 0.05f;
    }
    if (!peaking && mag > LEVELS[level] && fabsf(total - 1.0f) > 0.25f && millis() - lastHit > 300) {
      peaking = true; peakStart = millis(); pkMag = 0;
    }
    if (peaking && mag > pkMag) { pkMag = mag; pkX = dx; pkY = dy; pkZ = dz; }
  }
  if (peaking && millis() - peakStart >= 15) finishPeak();
}
