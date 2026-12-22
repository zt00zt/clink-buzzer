// Clink Buzzer B 免焊版（Wokwi 模擬）：兩個螢幕代表兩個 M5StickS3
// Wokwi 沒有 M5StickS3，用同系列 ESP32-S3 加兩個彩色螢幕代替；實體不用接這些線
// 按紅鈕＝碰杯、藍鈕＝放桌、綠鈕＝喝一口（鍵盤 1、2、3 也可以）
#include <Wire.h>
#include <SPI.h>
#include <Adafruit_ILI9341.h>
const int SDA_PIN = 4, SCL_PIN = 5;
const int BTN[] = {15, 16, 17};         // 碰杯、放桌、喝一口
const int BUZ[] = {6, 7};
Adafruit_ILI9341 lcd[2] = {Adafruit_ILI9341(8, 10, -1), Adafruit_ILI9341(13, 10, -1)};
const uint16_t COLOR[] = {0xFAF4, 0xCF69};
const char* NAME[] = {"Do", "Mi"};
void face(int i) {                      // 開機畫一次整個螢幕
  lcd[i].fillScreen(COLOR[i]); lcd[i].setTextColor(0);
  lcd[i].setTextSize(3); lcd[i].setCursor(12, 12); lcd[i].printf("CUP %d", i + 1);
  lcd[i].setTextSize(10); lcd[i].setCursor(60, 115); lcd[i].print(NAME[i]);
}
void show(int i, const char* r, bool flash) {   // 之後只改下面一條狀態列（畫得快）
  lcd[i].fillRect(0, 272, 240, 48, flash ? 0xFFFF : (r[0] == 'T' ? 0x0000 : COLOR[i]));
  lcd[i].setTextColor(r[0] == 'T' ? 0xFFFF : 0); lcd[i].setTextSize(3); lcd[i].setCursor(12, 285); lcd[i].print(r);
}
void idle(int i) { show(i, "ready", false); }
void begin() { SPI.begin(12, -1, 11); for (int i = 0; i < 2; i++) { lcd[i].begin(); lcd[i].setRotation(0); face(i); idle(i); } }

const float TH = 1.2, SIDE = 0.55;      // 撞擊門檻(g)、側撞比例
struct Cup { uint8_t addr; float g[3]; float pk[3]; float mag; bool on; uint32_t t0, last; };
Cup cup[2] = {{0x68, {0, 0, 1}}, {0x69, {0, 0, 1}}};
const char* NOTE[] = {"Do", "Mi"};
const int FREQ[] = {523, 659};
void beep(int i) { ledcAttach(BUZ[i], FREQ[i], 8); ledcWrite(BUZ[i], 128); }   // 響的時候才開 PWM
void hush(int i) { ledcDetach(BUZ[i]); pinMode(BUZ[i], OUTPUT); digitalWrite(BUZ[i], LOW); }  // 平常腳位拉低＝安靜
int act = 0; uint32_t actAt = 0;        // 1 碰杯 2 放桌 3 喝一口
bool hit[2], group = false; uint32_t groupAt = 0, quietAt = 0;

void wr(uint8_t a, uint8_t r, uint8_t v) { Wire.beginTransmission(a); Wire.write(r); Wire.write(v); Wire.endTransmission(); }
bool readCup(int i, float* a) {
  Wire.beginTransmission(cup[i].addr); Wire.write(0x3B); Wire.endTransmission(false);
  if (Wire.requestFrom((int)cup[i].addr, 6) != 6) return false;
  for (int k = 0; k < 3; k++) { int h = Wire.read(), l = Wire.read(); a[k] = (int16_t)((h << 8) | l) / 4096.0; }
  uint32_t t = millis() - actAt;        // 按鈕：把動作加到感測值上
  if (act == 1 && t < 16) a[0] += 2.0 * sin(PI * t / 16);
  if (act == 2 && t < 16) a[2] += 2.0 * sin(PI * t / 16);
  if (act == 3 && t < 2400) {
    float d = t < 800 ? t / 800.0 : (t < 1600 ? 1 : (2400 - t) / 800.0);
    a[0] = sin(1.4 * d); a[1] = 0; a[2] = cos(1.4 * d);
  }
  return true;
}
void sense(int i) {
  Cup& c = cup[i]; float a[3], d[3], m = 0, s = 0;
  if (!readCup(i, a)) return;
  for (int k = 0; k < 3; k++) { d[k] = a[k] - c.g[k]; m += d[k] * d[k]; s += a[k] * a[k]; }
  m = sqrt(m); s = fabs(sqrt(s) - 1);
  if (!c.on && s < 0.08) for (int k = 0; k < 3; k++) c.g[k] += d[k] * 0.02;
  if (!c.on && m > TH && s > 0.15 && millis() - c.last > 300) { c.on = true; c.t0 = millis(); c.mag = 0; }
  if (!c.on) return;
  if (m > c.mag) { c.mag = m; for (int k = 0; k < 3; k++) c.pk[k] = d[k]; }
  if (millis() - c.t0 < 12) return;
  c.on = false; c.last = millis();
  float n = 0, al = 0;
  for (int k = 0; k < 3; k++) { n += c.g[k] * c.g[k]; al += c.pk[k] * c.g[k]; }
  al /= sqrt(n);
  float side = sqrt(fmax(0, c.mag * c.mag - al * al)) / c.mag;
  bool ok = side >= SIDE;
  Serial.printf("%s cup %s  peak %.1fg  side %.2f\n", ok ? "CLINK" : "TABLE", NOTE[i], c.mag, side);
  if (!ok) { show(i, "TABLE", false); return; }
  if (!group) { group = true; groupAt = millis(); hit[0] = hit[1] = false; }
  hit[i] = true;
}
void closeGroup() {
  group = false;
  Serial.println(hit[0] && hit[1] ? ">>> Do + Mi !" : ">>> one cup only");
  for (int i = 0; i < 2; i++) if (hit[i]) beep(i);
  quietAt = millis() + 400;
  for (int i = 0; i < 2; i++) if (hit[i]) show(i, "CLINK", true);
}
volatile int pend = 0;                  // 按鈕用中斷記下來，畫螢幕時按也不會漏
void IRAM_ATTR b1() { pend = 1; }
void IRAM_ATTR b2() { pend = 2; }
void IRAM_ATTR b3() { pend = 3; }
void buttons() {
  if (pend && millis() - actAt > 400) { act = pend; actAt = millis(); }
  pend = 0;
}
void setup() {
  Serial.begin(115200);
  Wire.begin(SDA_PIN, SCL_PIN); Wire.setClock(400000);
  for (auto& c : cup) { wr(c.addr, 0x6B, 0); wr(c.addr, 0x1C, 0x10); }
  for (int b : BTN) pinMode(b, INPUT_PULLUP);
  attachInterrupt(BTN[0], b1, FALLING); attachInterrupt(BTN[1], b2, FALLING); attachInterrupt(BTN[2], b3, FALLING);
  for (int i = 0; i < 2; i++) hush(i);
  begin();
  Serial.println("Clink Buzzer ready");
}
void loop() {
  buttons(); sense(0); sense(1);
  if (group && millis() - groupAt > 60) closeGroup();
  if (quietAt && millis() > quietAt) { quietAt = 0; for (int i = 0; i < 2; i++) { hush(i); idle(i); } }
  delay(2);
}
