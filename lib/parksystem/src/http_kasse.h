#pragma once
// Client-Seite der Kassen-Schnittstelle: Die Schranke fragt eine Kasse auf
// einem anderen Pico ueber HTTP (Spezifikation: docs/schnittstelle-kasse.md).
//
// HttpKasse implementiert IKasse, die Schranke merkt also nicht, ob die Kasse
// lokal (Kasse) oder entfernt (HttpKasse) laeuft.
//
// Aufbau (Tipp aus A07-01): Das Auswerten der Antwort (Statuscode pruefen,
// JSON lesen) ist vom HTTP-Aufruf getrennt. Die werte...Aus()-Funktionen sind
// reine Funktionen und lassen sich ohne WLAN testen.
//
// Regeln (Spezifikation Kap. "Verhalten der Schranke"):
//  - Jede Antwort, die nicht genau der Spezifikation entspricht, gilt als
//    Stoerung -> Schranke bleibt zu (sicherer Zustand).
//  - GET-Anfragen werden bei Timeout / Verbindungsfehler genau 1x wiederholt,
//    POST-Anfragen nie (sonst droht eine doppelte Einfahrt).

#include <stddef.h>
#include <stdint.h>
#include "schnittstellen.h"

// Grund, falls eine Antwort als Stoerung gewertet wird (fuer das Protokoll)
#define GRUND_TIMEOUT          "Timeout"
#define GRUND_NICHT_ERREICHBAR "nicht erreichbar"
#define GRUND_KEIN_JSON        "Antwort ist kein gueltiges JSON"
#define GRUND_FELD_FEHLT       "Pflichtfeld fehlt oder hat falschen Typ"
#define GRUND_FALSCHES_KZ      "Antwort gehoert zu anderem Kennzeichen"
#define GRUND_STATUS           "unerwarteter HTTP-Statuscode"

// --- Auswertung (ohne Netzwerk) -------------------------------------------
// grund: nullptr, wenn die Antwort gueltig war, sonst GRUND_...
Bezahlstatus werteBezahltAus(const HttpAntwort& a, const char* kz, uint32_t* gebuehr, const char*& grund);
int werteFreiAus(const HttpAntwort& a, const char*& grund);                 // -1 = Stoerung
Einfahrt werteEinfahrtAus(const HttpAntwort& a, const char* kz, const char*& grund);
bool werteAusfahrtAus(const HttpAntwort& a, const char* kz, const char*& grund);

// "ZH 123456" -> "ZH%20123456" (alles ausser A-Z a-z 0-9 - _ . ~ wird kodiert)
bool kodiereUrl(const char* text, char* ziel, size_t groesse);

// --- IKasse ueber HTTP ------------------------------------------------------
class HttpKasse : public IKasse {
 public:
  HttpKasse(IHttpClient& http, IProtokoll& protokoll) : http_(http), protokoll_(protokoll) {}

  int freiePlaetze() override;
  Einfahrt einfahren(const char* kz, bool manuell) override;
  Bezahlstatus bezahlstatus(const char* kz, uint32_t* gebuehrRappen) override;
  bool ausfahren(const char* kz) override;

 private:
  HttpAntwort getMitWiederholung(const char* pfad);
  void protokolliere(const char* aktion, const HttpAntwort& a, const char* grund);

  IHttpClient& http_;
  IProtokoll& protokoll_;
};
