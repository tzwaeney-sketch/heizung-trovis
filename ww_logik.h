#pragma once
// Warmwasser- und Heizprogramm (V60). Reine Rechenlogik ohne ESPHome, damit sie am PC testbar ist (test/ww_test.cpp).
// Aufruf jede Minute. Ergebnis: Soll/Halte fuer den TROVIS; 20/20 = nicht laden.
#include <cmath>
#include <cstdint>

namespace ww {

struct Ein {
  int64_t jetzt;       // Sekunden
  int stunde, minute;
  int wochentag;       // 1 = Sonntag ... 7 = Samstag
  float speicher;      // Grad, NAN wenn unbekannt
  bool urlaub;         // Warmwasser ganz aus, auch keine Desinfektion
  bool hygiene;        // einmal auf 60 Grad aufheizen
  bool besuch{false};  // viel Besuch: frueher und voller nachladen, 9 bis 23 Uhr
};

struct Aus {
  float soll{20}, halte{20};
  bool hygiene_fertig{false};
  const char *grund{"aus"};
};

struct Zustand {
  bool laedt{false}, morgen{false};
  int64_t start{0}, sperre_bis{0}, ref_zeit{0}, hyg_start{0};
  float ref{0};
};

static const int64_t MIN = 60;

inline Aus rechne(Zustand &z, const Ein &e) {
  Aus a;
  auto setze = [&a](float s, float h, const char *g) { a.soll = s; a.halte = h; a.grund = g; };
  const bool ok = !std::isnan(e.speicher) && e.speicher > 3 && e.speicher < 95;
  const bool we = e.wochentag == 1 || e.wochentag == 7;
  const int h = e.stunde;

  // 1. Einmal auf 60 Grad (vor der Rueckkehr aus dem Urlaub), hoechstens 4 Stunden
  if (e.hygiene) {
    if (z.hyg_start == 0) z.hyg_start = e.jetzt;
    z.laedt = false;
    // Fertig ab 59 am Fuehler: am 27.12.2026 blieb er bei 59,1 stehen (Vorlauf 63,5, Ruecklauf 69,8)
    if ((ok && e.speicher >= 59.0f) || e.jetzt - z.hyg_start >= 240 * MIN) {
      z.hyg_start = 0;
      a.hygiene_fertig = true;
      return a;
    }
    setze(60, 55, "Aufheizen 60");
    return a;
  }
  z.hyg_start = 0;

  // 2. Urlaub: nichts laden. Vor der Rueckkehr laeuft einmal Punkt 1.
  if (e.urlaub) { z.laedt = z.morgen = false; a.grund = "Urlaub"; return a; }
  // Feste Fenster
  if (h == 16) {
    z.laedt = false; z.sperre_bis = 0;
    setze(56, 55, "Nachmittag");
    return a;
  }
  // Werktags ab 4 Uhr, bei fast leerem Speicher ab 3:30. Bis 5 Uhr, wenn 45 Grad noch fehlen bis 5:30.
  const int m = h * 60 + e.minute;
  if (we || m < 210 || m >= 330) z.morgen = false;
  else if (m < 240) z.morgen = z.morgen || (ok && e.speicher < 35);
  else if (m < 300) z.morgen = true;
  else z.morgen = z.morgen && ok && e.speicher < 45;
  if (z.morgen) { z.laedt = false; setze(45, 43, "Morgen"); return a; }
  if (we && (h == 7 || h == 8)) { z.laedt = false; setze(48, 46, "Morgen"); return a; }

  // 3. Nachladen nach Verbrauch (Baden, viel Duschen), nur 10 bis 22 Uhr
  if (!ok || h < (e.besuch ? 9 : 10) || h >= (e.besuch ? 23 : 22)) { z.laedt = false; return a; }

  if (z.laedt) {
    if (e.speicher < z.ref) z.ref = e.speicher;  // waehrend des Zapfens faellt der Speicher noch
    bool stopp = e.speicher >= (e.besuch ? 54 : 50) || e.jetzt - z.start >= 120 * MIN;
    if (!stopp && e.jetzt - z.ref_zeit >= 30 * MIN) {
      if (e.speicher < z.ref + 1.5f) stopp = true;  // es kommt kaum noch Waerme an: Heizung wieder freigeben
      z.ref = e.speicher; z.ref_zeit = e.jetzt;
    }
    if (stopp) { z.laedt = false; z.sperre_bis = e.jetzt + 45 * MIN; return a; }
  } else {
    // 15 bis 17 Uhr fuer den Duschabend vorsorgen, sonst erst wenn wirklich wenig da ist.
    // Der letzte Beginn ist 21:29 Uhr, bei Besuch 22:29 Uhr.
    const float grenze = (e.besuch || h == 15 || h == 17) ? 48.0f : 40.0f;
    if (e.speicher >= grenze || e.jetzt < z.sperre_bis || (h == (e.besuch ? 22 : 21) && e.minute >= 30)) return a;
    z.laedt = true; z.start = z.ref_zeit = e.jetzt; z.ref = e.speicher;
  }
  setze(56, 55, "Nachladen");
  return a;
}

// Heizkreis 1: Raumsoll, Niveau der Heizkurve und Grenzen des Vorlaufs.
// 22-5 Uhr Niveau -5: im Nachttest 23./24.12. hoerte damit das Pendeln auf (Ruecklauf 26-28 statt 27-57).
// Urlaub: Vorlauf hoechstens 10 Grad, damit bleibt das Ventil zu und nur der Frostschutz (Vorlauf 10) uebrig.
// Betriebsart Standby (HR40106) und AT-Abschaltwert (HR41036) wirken nicht, solange der Drehschalter auf Tag steht
// (beides am 27.12.2026 probiert).
// Nach dem Urlaub ist der Estrich kalt: aufheizen = true laesst die Nachtabsenkung weg.
struct Heiz { float raumsoll, niveau, vl_min, vl_max; };
inline Heiz heiz(int stunde, bool urlaub, bool aufheizen = false) {
  if (urlaub) return {15, -5, 10, 10};
  const bool nacht = stunde >= 22 && !aufheizen;
  const bool frueh = !aufheizen;
  return {nacht || (frueh && stunde < 4) ? 18.0f : 20.0f, nacht || (frueh && stunde < 5) ? -5.0f : 0.0f, 20, 45};
}

// Urlaubsende im Geraet, damit die Rueckkehr auch ohne Home Assistant klappt.
// plan = Zeitpunkt als JJJJMMTTHH in Ortszeit, 0 = kein Plan. Ist er erreicht, endet der Urlaub genau einmal.
// Danach 36 Stunden ohne Nachtabsenkung, damit der Estrich durchwaermt.
static const int64_t AUFHEIZ_DAUER = 36 * 60 * MIN;
inline int32_t zeitpunkt(int jahr, int monat, int tag, int stunde) {
  return ((jahr * 100 + monat) * 100 + tag) * 100 + stunde;
}
inline bool plan_gueltig(int32_t plan) {
  const int h = plan % 100, t = plan / 100 % 100, m = plan / 10000 % 100, j = plan / 1000000;
  return j >= 2026 && j <= 2099 && m >= 1 && m <= 12 && t >= 1 && t <= 31 && h <= 23;
}
// Ein faelliger Plan wird immer geloescht, auch ohne Urlaub: sonst beendet er nach frueherer Rueckkehr den naechsten Urlaub.
inline bool plan_faellig(int32_t plan, int32_t jetzt) { return plan_gueltig(plan) && jetzt >= plan; }
inline bool heizt_auf(int64_t urlaub_ende, int64_t jetzt) {
  return urlaub_ende > 0 && jetzt >= urlaub_ende && jetzt - urlaub_ende < AUFHEIZ_DAUER;
}

// Ruecklaufgrenze Warmwasser. Der Fuehler zeigt beim Laden rund 5 Grad mehr als der Vorlauf, mit 60 kommt der
// Speicher deshalb nie auf 60. Nur fuers Aufheizen und die Desinfektion (Mittwoch 16 Uhr) 70 erlauben.
inline float ruecklauf_max(const Ein &e) {
  return e.hygiene || (!e.urlaub && e.wochentag == 4 && e.stunde == 16) ? 70.0f : 60.0f;
}

}  // namespace ww
