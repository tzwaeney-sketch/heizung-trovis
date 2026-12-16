#pragma once
#include <Arduino.h>
#include <string>
namespace diag {
static const int TX = 5, RX = 4, MAXE = 200;
static volatile uint32_t et[MAXE]; static volatile uint8_t el[MAXE]; static volatile int en = 0;
static void IRAM_ATTR isr() { int n = en; if (n < MAXE) { et[n] = micros(); el[n] = GPIP(4); en = n + 1; } }
static void begin() { digitalWrite(TX, HIGH); pinMode(TX, OUTPUT); digitalWrite(TX, HIGH); pinMode(RX, INPUT_PULLUP); attachInterrupt(digitalPinToInterrupt(RX), isr, CHANGE); }
static uint16_t crc(const uint8_t *d, int n) { uint16_t c = 0xFFFF; while (n--) { c ^= *d++; for (int i = 0; i < 8; i++) c = (c & 1) ? (c >> 1) ^ 0xA001 : c >> 1; } return c; }
// par: 0=N 1=E 2=O
static void IRAM_ATTR txbyte(uint8_t b, uint32_t cyc, int par, int stop) {
  uint16_t f = (uint16_t) b << 1; int nb = 9;
  if (par) { int p = __builtin_parity(b); if (par == 2) p = !p; f |= p << nb; nb++; }
  for (int i = 0; i < stop; i++) f |= 1 << nb++;
  bool lock = cyc < 20000;
  if (lock) noInterrupts();
  uint32_t t = ESP.getCycleCount();
  for (int i = 0; i < nb; i++) { if ((f >> i) & 1) GPOS = 1 << TX; else GPOC = 1 << TX; t += cyc; while ((int32_t)(ESP.getCycleCount() - t) < 0) {} }
  if (lock) interrupts();
}
static void send(int baud, int par, int stop, int addr, int fn, int reg, int cnt) {
  uint8_t q[8] = {(uint8_t) addr, (uint8_t) fn, (uint8_t)(reg >> 8), (uint8_t) reg, (uint8_t)(cnt >> 8), (uint8_t) cnt};
  uint16_t c = crc(q, 6); q[6] = c & 255; q[7] = c >> 8;
  uint32_t cyc = ESP.getCpuFreqMHz() * 1000000UL / baud;
  for (int i = 0; i < 8; i++) txbyte(q[i], cyc, par, stop);
}
static int level_at(uint32_t t, int n) { int l = 1; for (int i = 0; i < n && (int32_t)(t - et[i]) >= 0; i++) l = el[i]; return l; }
static std::string decode(int baud, int par, int n, int *cntout) {
  std::string s; char b[4]; int cnt = 0; float bit = 1e6f / baud; uint32_t last = 0; bool first = true; int frame = 1 + 8 + (par ? 1 : 0);
  for (int i = 0; i < n; i++) {
    if (el[i] != 0 || (!first && (int32_t)(et[i] - last) < 0)) continue;
    uint8_t v = 0; for (int k = 0; k < 8; k++) if (level_at(et[i] + (uint32_t)((1.5f + k) * bit), n)) v |= 1 << k;
    sprintf(b, "%02X", v); if (s.size() < 60) s += b; cnt++; first = false; last = et[i] + (uint32_t)((frame + 0.3f) * bit);
  }
  *cntout = cnt; return s;
}
static std::string edges(int n) { std::string s; char b[16]; for (int i = 1; i < n && s.size() < 150; i++) { sprintf(b, "%d:%u ", el[i - 1], (unsigned)(et[i] - et[i - 1])); s += b; } return s; }
// Einzelmessung
static int pb = 9600, pp = 0; static uint32_t due = 0; static int seq = 0;
static void probe(int baud, int par, int stop, int addr, int fn, int reg, int cnt, int ms, bool tx) {
  pb = baud; pp = par; if (tx) send(baud, par, stop, addr, fn, reg, cnt); en = 0; due = millis() + ms;
}
// Suchlauf
static const int BA[] = {19200, 9600, 4800, 38400, 2400, 1200}; static const int AD[] = {1, 255, 247, 246};
static int sc = -1; static std::string hits;
}
