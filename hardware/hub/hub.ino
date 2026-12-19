// Clink Buzzer：接收端程式（插在電腦上的那一支 M5StickC Plus2）
// --------------------------------------------------------------
// 這一支不用改任何東西，直接上傳就好。
// 它會收到每個杯子的「碰杯」訊號，再透過 USB 傳給網頁：
//   CLINK,0   ← 0 號杯子（Do）被碰了
// 網頁收到後，會把 0.2 秒內一起響的杯子算成同一次乾杯。

#include <M5StickCPlus2.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

const int CHANNEL = 1;   // 要和杯子程式的 CHANNEL 一樣

struct Msg { uint8_t cup; uint32_t seq; };

const char* NOTE[] = {"Do", "Mi", "Sol", "La", "Do+"};
volatile int queueCup[16];
volatile uint8_t qHead = 0, qTail = 0;
uint32_t count = 0;
uint32_t lastSeq[5] = {0, 0, 0, 0, 0};

void push(int cup) {
  uint8_t next = (qHead + 1) % 16;
  if (next != qTail) { queueCup[qHead] = cup; qHead = next; }
}

#if ESP_ARDUINO_VERSION_MAJOR >= 3
void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
#else
void onRecv(const uint8_t *mac, const uint8_t *data, int len) {
#endif
  if (len != sizeof(Msg)) return;
  Msg m;
  memcpy(&m, data, sizeof(m));
  if (m.cup > 4 || m.seq == lastSeq[m.cup]) return;
  lastSeq[m.cup] = m.seq;
  push(m.cup);
}

void screen(const char *line) {
  auto &d = StickCP2.Display;
  d.fillScreen(TFT_BLACK);
  d.setTextColor(TFT_WHITE);
  d.setTextDatum(top_left);
  d.setTextSize(2);
  d.drawString("CLINK HUB", 8, 8);
  d.setTextSize(3);
  d.drawString(line, 8, 50);
  d.setTextSize(1);
  d.setCursor(8, 115);
  d.printf("clinks received: %lu", (unsigned long)count);
}

void setup() {
  auto cfg = M5.config();
  StickCP2.begin(cfg);
  StickCP2.Display.setRotation(1);
  Serial.begin(115200);

  WiFi.mode(WIFI_STA);
  esp_wifi_set_channel(CHANNEL, WIFI_SECOND_CHAN_NONE);
  if (esp_now_init() != ESP_OK) {
    screen("ESP-NOW error");
    while (true) delay(1000);
  }
  esp_now_register_recv_cb(onRecv);
  screen("waiting...");
  Serial.println("HUB,READY");
}

void loop() {
  StickCP2.update();
  while (qTail != qHead) {
    int cup = queueCup[qTail];
    qTail = (qTail + 1) % 16;
    count++;
    Serial.printf("CLINK,%d\n", cup);
    char buf[24];
    snprintf(buf, sizeof(buf), "cup %d %s", cup, NOTE[cup]);
    screen(buf);
  }
  if (StickCP2.BtnA.wasPressed()) {   // 測試：假裝 0 號和 1 號一起碰
    Serial.println("CLINK,0");
    Serial.println("CLINK,1");
    screen("test 0+1");
  }
}
