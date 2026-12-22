// Clink Buzzer 接收端程式（插在電腦上的那一支 M5StickS3）
// 這支完全不用改，直接上傳。
// 正面大按鈕：假裝 Do 和 Mi 碰杯一次（測試網頁有沒有聲音）

#include <M5Unified.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

const int CHANNEL = 1;            // 要和杯子一樣
const uint32_t PAIR_MS = 60;      // 60 毫秒內一起響，才算兩杯互碰

struct Msg { uint8_t cup; uint32_t seq; uint8_t peak10; uint8_t lat100; };
const char* NOTE[] = {"Do", "Mi", "Sol", "La", "Do+"};

QueueHandle_t inbox;
uint32_t lastSeq[5] = {0, 0, 0, 0, 0};
bool open_ = false, inGroup[5];
uint32_t openAt = 0, lastBeat = 0;

#if ESP_ARDUINO_VERSION_MAJOR >= 3
void onRecv(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
#else
void onRecv(const uint8_t* mac, const uint8_t* data, int len) {
#endif
  if (len != sizeof(Msg)) return;
  Msg m; memcpy(&m, data, sizeof(m));
  if (m.cup > 4) return;
  xQueueSend(inbox, &m, 0);
}

void screen(const String& big, const char* small) {
  M5.Display.fillScreen(TFT_BLACK);
  M5.Display.setTextColor(TFT_WHITE);
  M5.Display.setTextDatum(top_left);
  M5.Display.setTextSize(2);
  M5.Display.drawString("CLINK HUB", 8, 8);
  M5.Display.setTextSize(3);
  M5.Display.drawString(big, 8, 50);
  M5.Display.setTextSize(2);
  M5.Display.drawString(small, 8, 105);
}

void closeGroup() {
  int n = 0; String ids = "", names = "";
  for (int i = 0; i < 5; i++) if (inGroup[i]) {
    ids += ","; ids += i;
    if (n) names += "+";
    names += NOTE[i]; n++;
  }
  Serial.println(String(n >= 2 ? "PAIR" : "SOLO") + ids);
  screen(names, n >= 2 ? "clink!" : "one cup only");
  open_ = false;
}

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  Serial.begin(115200);
  M5.Display.setRotation(1);
  inbox = xQueueCreate(32, sizeof(Msg));
  WiFi.mode(WIFI_STA);
  esp_wifi_set_channel(CHANNEL, WIFI_SECOND_CHAN_NONE);
  if (esp_now_init() != ESP_OK) { screen("ERROR", "wireless"); while (true) delay(1000); }
  esp_now_register_recv_cb(onRecv);
  screen("ready", "waiting...");
  Serial.println("HUB,READY,stick");
}

void loop() {
  M5.update();
  Msg m;
  while (xQueueReceive(inbox, &m, 0) == pdTRUE) {
    if (m.seq == lastSeq[m.cup]) continue;        // 同一筆送兩次，只算一次
    lastSeq[m.cup] = m.seq;
    Serial.printf("EV,%d,%.1f,%.2f,%lu\n", m.cup, m.peak10 / 10.0, m.lat100 / 100.0, (unsigned long)millis());
    if (!open_) { open_ = true; openAt = millis(); for (int i = 0; i < 5; i++) inGroup[i] = false; }
    inGroup[m.cup] = true;
  }
  if (open_ && millis() - openAt >= PAIR_MS) closeGroup();
  if (M5.BtnA.wasPressed()) { Serial.println("PAIR,0,1"); screen("Do+Mi", "test"); }
  if (millis() - lastBeat >= 2000) { lastBeat = millis(); Serial.println("HUB,OK"); }
}
