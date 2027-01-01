// g++ -std=c++17 -I.. ww_test.cpp -o /tmp/ww_test && /tmp/ww_test
#include "ww_logik.h"
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <vector>
static int fehler = 0;
#define SOLL(x) do { if (!(x)) { printf("FEHLER Zeile %d: %s\n", __LINE__, #x); fehler++; } } while (0)

struct Tag { std::vector<float> soll, temp; int lademin{0}; int starts{0}; };
// Einfaches Speichermodell: Ladung bringt rate Grad/min bis Vorlaufgrenze, sonst langsamer Verlust; zapf(minute) in Grad/min
Tag lauf(int wt, float t0, float rate, std::function<float(int)> zapf, bool urlaub = false, float deckel = 58) {
  ww::Zustand z; Tag d; float t = t0; bool alt = false;
  for (int m = 0; m < 1440; m++) {
    auto a = ww::rechne(z, {1000000 + m * 60, m / 60, m % 60, wt, t, urlaub, false});
    bool l = a.soll > 20 && t < a.soll;
    if (l) { t += rate * (deckel - t) / 40; d.lademin++; if (!alt) d.starts++; }
    alt = l;
    t -= zapf(m) + 0.003f; if (t < 12) t = 12;
    d.soll.push_back(a.soll); d.temp.push_back(t);
  }
  return d;
}
int main() {
  auto nichts = [](int) { return 0.f; };
  auto bad15 = [](int m) { return m >= 925 && m < 965 ? 0.7f : 0.f; };
  auto bad19 = [](int m) { return m >= 1140 && m < 1170 ? 1.0f : 0.f; };
  // Dienstag wie am 22.12.: Bad um 15:25
  auto a = lauf(3, 46, 0.6, bad15);
  SOLL(a.soll[4*60] == 45); SOLL(a.soll[5*60] == 20); SOLL(a.soll[16*60+5] == 56);
  SOLL(a.temp[18*60+30] >= 47);
  // Bad um 19 Uhr: wird von selbst nachgeladen, nachts nichts
  auto b = lauf(3, 46, 0.6, bad19);
  bool nach = false; for (int m = 1140; m < 1260; m++) nach |= b.soll[m] == 56;
  SOLL(nach); SOLL(b.temp[21*60+30] >= 45);
  for (int m = 22*60; m < 1440; m++) SOLL(b.soll[m] == 20);
  for (int m = 0; m < 240; m++) SOLL(b.soll[m] == 20);
  // Ohne Verbrauch kein Nachladen tagsueber
  auto c = lauf(3, 52, 0.6, nichts);
  for (int m = 600; m < 960; m++) SOLL(c.soll[m] == 20);
  for (int m = 1020; m < 1320; m++) SOLL(c.soll[m] == 20);
  // Es kommt keine Waerme an: nie endlos, hoechstens 30 min am Stueck, dann 45 min Pause fuer die Heizung
  auto d = lauf(3, 30, 0.0, nichts);
  int st = 0, mx = 0; for (int m = 17*60; m < 22*60; m++) { st = d.soll[m] > 20 ? st + 1 : 0; if (st > mx) mx = st; }
  SOLL(mx <= 31);
  // Urlaub: alles aus, auch Mittwoch 16 Uhr
  auto u = lauf(3, 30, 0.6, nichts, true); for (float s : u.soll) SOLL(s == 20);
  for (int wt = 1; wt <= 7; wt++) { auto w = lauf(wt, 15, 0.6, nichts, true); for (float s : w.soll) SOLL(s == 20); }
  // Heizkreis: 22-4 Uhr 18, Niveau -5 bis 5 Uhr, im Urlaub Vorlauf hoechstens 10
  for (int h = 0; h < 24; h++) { auto n = ww::heiz(h, false), v = ww::heiz(h, true);
    SOLL(n.raumsoll == (h >= 22 || h < 4 ? 18 : 20)); SOLL(n.niveau == (h >= 22 || h < 5 ? -5 : 0));
    SOLL(n.vl_min == 20 && n.vl_max == 45); SOLL(v.raumsoll == 15); SOLL(v.niveau == -5); SOLL(v.vl_min == 10 && v.vl_max == 10); }
  // Nach dem Urlaub 36 h ohne Nachtabsenkung, Urlaub selbst bleibt immer aus
  for (int h = 0; h < 24; h++) { auto n = ww::heiz(h, false, true), v = ww::heiz(h, true, true);
    SOLL(n.raumsoll == 20 && n.niveau == 0 && n.vl_min == 20 && n.vl_max == 45); SOLL(v.vl_max == 10 && v.raumsoll == 15); }
  SOLL(!ww::heizt_auf(0, 5000)); SOLL(ww::heizt_auf(1000, 1000)); SOLL(ww::heizt_auf(1000, 1000 + 36 * 3600 - 1));
  SOLL(!ww::heizt_auf(1000, 1000 + 36 * 3600)); SOLL(!ww::heizt_auf(5000, 1000));
  // Urlaubsende: erst ab der Stunde, nie bei leerem oder unsinnigem Plan
  const int32_t p = ww::zeitpunkt(2027, 5, 8, 9); SOLL(p == 2027050809);
  SOLL(!ww::plan_faellig(p, ww::zeitpunkt(2027, 5, 8, 8))); SOLL(ww::plan_faellig(p, p));
  SOLL(ww::plan_faellig(p, ww::zeitpunkt(2027, 5, 9, 0))); SOLL(ww::plan_faellig(ww::zeitpunkt(2026, 12, 31, 23), ww::zeitpunkt(2027, 1, 1, 0)));
  SOLL(!ww::plan_faellig(0, p)); SOLL(!ww::plan_faellig(2027139909, 2028010100));
  // Morgens: fast leerer Speicher startet 3:30, laeuft bis 45 Grad, spaetestens 5:30
  auto k = lauf(4, 25, 0.35, nichts);
  SOLL(k.soll[209] == 20); SOLL(k.soll[210] == 45); SOLL(k.soll[239] == 45); SOLL(k.soll[330] == 20);
  SOLL(k.temp[330] >= 44.5);
  auto k2 = lauf(4, 25, 0.0, nichts); SOLL(k2.soll[329] == 45); SOLL(k2.soll[330] == 20);
  auto k3 = lauf(4, 46, 0.6, nichts); SOLL(k3.soll[239] == 20); SOLL(k3.soll[240] == 45); SOLL(k3.soll[300] == 20);
  // Besuch: ab 9 Uhr unter 48 laden, bis 54, letzter Beginn 22:29, ab 23 Uhr aus
  { ww::Zustand v; auto f = [&v](int64_t t, int h, int m, float s, bool b) { return ww::rechne(v, {t, h, m, 5, s, false, false, b}).soll; };
    SOLL(f(1000, 8, 59, 44, true) == 20); SOLL(f(1060, 9, 0, 44, false) == 20); SOLL(f(1060, 9, 0, 44, true) == 56);
    SOLL(f(2000, 9, 15, 52, true) == 56); SOLL(f(2060, 9, 16, 54, true) == 20); SOLL(f(2120, 9, 17, 40, true) == 20);
    SOLL(f(2060 + 45 * 60, 10, 1, 40, true) == 56); }
  { ww::Zustand v; SOLL(ww::rechne(v, {1, 22, 30, 5, 30, false, false, true}).soll == 20);
    SOLL(ww::rechne(v, {1, 22, 29, 5, 30, false, false, true}).soll == 56); SOLL(ww::rechne(v, {100, 23, 0, 5, 30, false, false, true}).soll == 20); }
  // Ruecklaufgrenze: 70 nur beim Aufheizen und mittwochs 16 Uhr
  SOLL(ww::ruecklauf_max({1, 16, 5, 4, 50, false, false}) == 70); SOLL(ww::ruecklauf_max({1, 17, 0, 4, 50, false, false}) == 60);
  SOLL(ww::ruecklauf_max({1, 16, 5, 4, 50, true, false}) == 60); SOLL(ww::ruecklauf_max({1, 16, 5, 3, 50, false, false}) == 60);
  SOLL(ww::ruecklauf_max({1, 18, 0, 7, 50, false, true}) == 70);
  // Wochenende
  auto s = lauf(7, 40, 0.6, nichts); SOLL(s.soll[4*60] == 20); SOLL(s.soll[7*60] == 48); SOLL(s.soll[9*60] == 20);
  // Fuehler kaputt: feste Fenster ja, Nachladen nein
  ww::Zustand z; SOLL(ww::rechne(z, {1, 18, 0, 3, NAN, false, false}).soll == 20);
  SOLL(ww::rechne(z, {1, 16, 0, 3, NAN, false, false}).soll == 56);
  SOLL(ww::rechne(z, {1, 18, 0, 3, 3276.7f, false, false}).soll == 20);
  // Hygiene: bis 60, auch nachts, Abbruch nach 4 h
  ww::Zustand y; auto r = ww::rechne(y, {1000, 17, 0, 7, 20, true, true}); SOLL(r.soll == 60 && r.halte == 55);
  SOLL(ww::rechne(y, {5000, 19, 0, 7, 59.0f, true, true}).hygiene_fertig);
  { ww::Zustand q; SOLL(!ww::rechne(q, {5000, 19, 0, 7, 58.9f, true, true}).hygiene_fertig); }
  ww::Zustand x; ww::rechne(x, {1000, 17, 0, 7, 20, true, true});
  SOLL(ww::rechne(x, {1000 + 14400, 21, 0, 7, 50, true, true}).hygiene_fertig);
  printf("Bad 15:25: 17h %.1f 18h30 %.1f 22h %.1f, Lademinuten %d\n", a.temp[1020], a.temp[1110], a.temp[1320], a.lademin);
  printf("Bad 19:00: tiefst 19:30 %.1f 21:30 %.1f, Lademinuten %d\n", b.temp[1170], b.temp[1290], b.lademin);
  printf("ohne Waerme: laengste Ladung ab 17 Uhr %d min\n", mx);
  puts(fehler ? "NICHT BESTANDEN" : "ALLES BESTANDEN"); return fehler != 0;
}
