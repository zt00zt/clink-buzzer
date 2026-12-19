// Clink Buzzer 杯套 v3：接收端程式（插在電腦上的那一塊 XIAO ESP32-C3）
// --------------------------------------------------------------
// 接上天線就好，不用改程式。v3 由接收端自己配對：
//   收到第一個杯子後等 60 毫秒，這段時間內收到的其他杯子算同一次碰杯。
// 透過 USB 傳給網頁的格式：
//   PAIR,0,2      ← 0 號和 2 號一起碰（Do＋Sol）
//   SOLO,3        ← 只有 3 號響，沒有配對（網頁只輕輕響一聲，不錄進唱盤）
//   EV,cup,peak,side,ms  ← 每個收到的事件，做驗證記錄用
//   HUB,OK        ← 每 2 秒一次，網頁用來確認接收端還活著
// 序列埠監控視窗輸入 t：假裝 0 號和 1 號一起碰。

#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

const int CHANNEL = 1;           // 要和杯子程式一樣
const uint32_t PAIR_MS = 60;     // 配對時間窗

struct Msg { uint8_t cup; uint32_t seq; uint8_t peak10; uint8_t lat100; };
struct Ev { uint8_t cup, peak10, lat100; uint32_t ms; };

volatile Ev q[32];
volatile uint8_t qHead = 0, qTail = 0;
uint32_t lastSeq[5] = {0, 0, 0, 0, 0};

bool grpOpen = false; uint32_t openAt = 0; bool inGroup[5];
uint32_t lastBeat = 0;

#if ESP_ARDUINO_VERSION_MAJOR >= 3
void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
#else
void onRecv(const uint8_t *mac, const uint8_t *data, int len) {
#endif
  Msg m;
  if (len == sizeof(Msg)) memcpy(&m, data, sizeof(m));
  else if (len >= 8) { memcpy(&m, data, 8); m.peak10 = 0; m.lat100 = 100; }   // v2 杯子也收
  else return;
  if (m.cup > 4 || m.seq == lastSeq[m.cup]) return;   // 同一筆送兩次，只算一次
  lastSeq[m.cup] = m.seq;
  uint8_t next = (qHead + 1) % 32;
  if (next == qTail) return;
  q[qHead].cup = m.cup; q[qHead].peak10 = m.peak10; q[qHead].lat100 = m.lat100; q[qHead].ms = millis();
  qHead = next;
}

void closeGroup() {
  int n = 0; String out = "";
  for (int i = 0; i < 5; i++) if (inGroup[i]) { out += ","; out += i; n++; }
  String line = (n >= 2) ? "PAIR" : "SOLO";
  line += out;
  Serial.println(line);
  grpOpen = false;
}

void setup() {
  Serial.begin(115200);
  WiFi.mode(WIFI_STA);
  esp_wifi_set_channel(CHANNEL, WIFI_SECOND_CHAN_NONE);
  if (esp_now_init() != ESP_OK) { while (true) { Serial.println("ESP-NOW error"); delay(1000); } }
  esp_now_register_recv_cb(onRecv);
  Serial.println("HUB,READY,v3");
}

void loop() {
  while (qTail != qHead) {
    Ev e; e.cup = q[qTail].cup; e.peak10 = q[qTail].peak10; e.lat100 = q[qTail].lat100; e.ms = q[qTail].ms;
    qTail = (qTail + 1) % 32;
    Serial.printf("EV,%d,%.1f,%.2f,%lu\n", e.cup, e.peak10 / 10.0, e.lat100 / 100.0, (unsigned long)e.ms);
    if (!grpOpen) { grpOpen = true; openAt = e.ms; for (int i = 0; i < 5; i++) inGroup[i] = false; }
    inGroup[e.cup] = true;
  }
  if (grpOpen && millis() - openAt >= PAIR_MS) closeGroup();
  if (millis() - lastBeat >= 2000) { lastBeat = millis(); Serial.println("HUB,OK"); }
  if (Serial.available() && Serial.read() == 't') Serial.println("PAIR,0,1");
}
