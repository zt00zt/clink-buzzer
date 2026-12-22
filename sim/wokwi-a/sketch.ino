// Clink Buzzer A 焊接版（Wokwi 模擬）：一塊 XIAO 同時扮演兩個杯子和接收端
// 按紅鈕＝碰杯、藍鈕＝放桌、綠鈕＝喝一口（鍵盤 1、2、3 也可以）
#include <Wire.h>
#include <Adafruit_NeoPixel.h>
const int SDA_PIN = D4, SCL_PIN = D5;   // 跟實體接線一樣
const int BTN[] = {D1, D3, D10};        // 碰杯、放桌、喝一口
const int BUZ[] = {D8, D9};
Adafruit_NeoPixel led(2, D2, NEO_GRB + NEO_KHZ800);
void idle(int i) { led.setPixelColor(i, i ? led.Color(50, 60, 19) : led.Color(64, 24, 40)); led.show(); }
void show(int i, const char* r, bool flash) { if (flash) { led.setPixelColor(i, 255, 255, 255); led.show(); } }
void begin() { led.begin(); idle(0); idle(1); }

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
void buttons() {
  static bool was[3];
  for (int b = 0; b < 3; b++) {
    bool p = digitalRead(BTN[b]) == LOW;
    if (p && !was[b] && millis() - actAt > 400) { act = b + 1; actAt = millis(); }
    was[b] = p;
  }
}
void setup() {
  Serial.begin(115200);
  Wire.begin(SDA_PIN, SCL_PIN); Wire.setClock(400000);
  for (auto& c : cup) { wr(c.addr, 0x6B, 0); wr(c.addr, 0x1C, 0x10); }
  for (int b : BTN) pinMode(b, INPUT_PULLUP);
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
