// Clink Buzzer 杯套 v2：接收端程式（插在電腦上的那一塊 XIAO ESP32-C3）
// --------------------------------------------------------------
// 這一塊只要接上附的天線，不用接其他東西，也不用改程式，直接上傳就好。
// 它收到杯子的訊號後，透過 USB 傳給網頁：
//   CLINK,0   ← 0 號杯子（Do）被碰了
// 網頁會把 0.2 秒內一起響的杯子算成同一次乾杯。
// 在序列埠監控視窗輸入 t，可以假裝 0 號和 1 號一起碰（測試網頁用）。

#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

const int CHANNEL = 1;       // 要和杯子程式的 CHANNEL 一樣

struct Msg { uint8_t cup; uint32_t seq; };

volatile int queueCup[16];
volatile uint8_t qHead = 0, qTail = 0;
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
  if (m.cup > 4 || m.seq == lastSeq[m.cup]) return;   // 同一筆送兩次，只算一次
  lastSeq[m.cup] = m.seq;
  push(m.cup);
}

void setup() {
  Serial.begin(115200);
  WiFi.mode(WIFI_STA);
  esp_wifi_set_channel(CHANNEL, WIFI_SECOND_CHAN_NONE);
  if (esp_now_init() != ESP_OK) {
    while (true) { Serial.println("ESP-NOW error"); delay(1000); }
  }
  esp_now_register_recv_cb(onRecv);
  delay(1500);
  Serial.println("HUB,READY");
}

void loop() {
  while (qTail != qHead) {
    int cup = queueCup[qTail];
    qTail = (qTail + 1) % 16;
    Serial.printf("CLINK,%d\n", cup);
  }
  if (Serial.available() && Serial.read() == 't') {
    Serial.println("CLINK,0");
    Serial.println("CLINK,1");
  }
}
