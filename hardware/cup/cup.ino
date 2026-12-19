// Clink Buzzer：杯子程式（裝在每一個杯子上的 M5StickC Plus2）
// --------------------------------------------------------------
// 你只需要改「CUP_ID」那一行，其他都不用動。
//   0 = Do  粉紅氣泡酒（粉紅）
//   1 = Mi  Mojito（萊姆）
//   2 = Sol 冰啤酒（黃）
//   3 = La  紅酒（紅）
//   4 = 高Do 藍色夏威夷（藍）
//
// 按鈕：
//   正面大按鈕 A：換碰杯靈敏度（太容易誤觸就調大，碰了沒反應就調小）
//   側面按鈕 B：假裝碰杯一次（測試用，不用真的碰）

#include <M5StickCPlus2.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

const int CUP_ID = 0;   // ★ 每個杯子改這裡：0、1、2、3、4

const char* NOTE[]  = {"Do", "Mi", "Sol", "La", "Do+"};
const char* DRINK[] = {"Pink Bubbly", "Mojito", "Beer", "Red Wine", "Blue Hawaii"};
const uint8_t RGB[][3] = {{255, 95, 162}, {201, 238, 76}, {255, 201, 60}, {232, 64, 28}, {46, 81, 196}};
const int TONE_HZ[] = {523, 659, 784, 880, 1047};

const float LEVELS[] = {0.6, 0.9, 1.2, 1.6, 2.0};  // 靈敏度（g）：數字越大越不敏感
int level = 2;

const int CHANNEL = 1;   // 所有杯子和接收端都用同一個頻道

uint8_t BROADCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
struct Msg { uint8_t cup; uint32_t seq; };
uint32_t seq = 0;
uint32_t lastHit = 0;

uint16_t cupColor() { return StickCP2.Display.color565(RGB[CUP_ID][0], RGB[CUP_ID][1], RGB[CUP_ID][2]); }
bool darkText() { return CUP_ID <= 2; }

void draw(bool flash) {
  auto &d = StickCP2.Display;
  d.fillScreen(flash ? TFT_WHITE : cupColor());
  d.setTextColor(flash ? TFT_BLACK : (darkText() ? TFT_BLACK : TFT_WHITE));
  d.setTextDatum(middle_center);
  d.setTextSize(5);
  d.drawString(NOTE[CUP_ID], d.width() / 2, 50);
  d.setTextSize(2);
  d.drawString(DRINK[CUP_ID], d.width() / 2, 98);
  d.setTextSize(1);
  d.setTextDatum(top_left);
  d.setCursor(6, 6);
  d.printf("CUP %d   level %.1fg", CUP_ID, LEVELS[level]);
}

void sendClink() {
  Msg m = {(uint8_t)CUP_ID, ++seq};
  esp_now_send(BROADCAST, (uint8_t *)&m, sizeof(m));
  delay(4);
  esp_now_send(BROADCAST, (uint8_t *)&m, sizeof(m));   // 同一筆送兩次，現場訊號亂也比較不會漏；接收端會去掉重複
  StickCP2.Speaker.tone(TONE_HZ[CUP_ID], 120);
  draw(true);
  delay(60);
  draw(false);
  Serial.printf("CLINK sent, cup %d, #%lu\n", CUP_ID, (unsigned long)seq);
}

void setup() {
  auto cfg = M5.config();
  StickCP2.begin(cfg);
  StickCP2.Display.setRotation(1);
  StickCP2.Speaker.setVolume(90);
  Serial.begin(115200);

  WiFi.mode(WIFI_STA);
  esp_wifi_set_channel(CHANNEL, WIFI_SECOND_CHAN_NONE);
  if (esp_now_init() != ESP_OK) {
    StickCP2.Display.fillScreen(TFT_RED);
    StickCP2.Display.drawString("ESP-NOW error", 10, 60);
    while (true) delay(1000);
  }
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, BROADCAST, 6);
  peer.channel = CHANNEL;
  peer.encrypt = false;
  esp_now_add_peer(&peer);

  draw(false);
}

void loop() {
  StickCP2.update();

  if (StickCP2.BtnA.wasPressed()) {          // 換靈敏度
    level = (level + 1) % 5;
    draw(false);
  }
  if (StickCP2.BtnB.wasPressed()) {          // 測試：假裝碰杯
    sendClink();
  }

  if (StickCP2.Imu.update()) {
    auto d = StickCP2.Imu.getImuData();
    float g = sqrtf(d.accel.x * d.accel.x + d.accel.y * d.accel.y + d.accel.z * d.accel.z);
    float impact = fabsf(g - 1.0f);           // 扣掉地心引力
    if (impact > LEVELS[level] && millis() - lastHit > 350) {
      lastHit = millis();
      sendClink();
    }
  }
}
