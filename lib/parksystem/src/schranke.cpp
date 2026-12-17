#include "schranke.h"

#include <stdio.h>
#include <string.h>
#include "parameter.h"

static const char* const ZUSTAENDE[] = {"bereit", "nicht_erkannt", "hilfe", "offen", "gesperrt"};

const char* zustandText(Zustand z) { return ZUSTAENDE[static_cast<int>(z)]; }

Schranke::Schranke(const char* id, bool einfahrt, ISchrankenAntrieb& antrieb, IKasse& kasse,
                   IUhr& uhr, IProtokoll& protokoll)
    : id_(id), einfahrt_(einfahrt), antrieb_(antrieb), kasse_(kasse), uhr_(uhr), protokoll_(protokoll) {}

void Schranke::start() { zuruecksetzen(); }

void Schranke::zuruecksetzen() { melde(Zustand::BEREIT, "", TYP_INFO); }

void Schranke::melde(Zustand z, const char* text, const char* typ) {
  zustand_ = z;
  if (text != meldung_) snprintf(meldung_, sizeof(meldung_), "%s", text);
  typ_ = typ;
  seit_ = uhr_.laufzeitMs();
  if (z == Zustand::OFFEN) antrieb_.oeffnen(); else antrieb_.schliessen();

  char log[200];
  snprintf(log, sizeof(log), "[%s] %s: %s", id_, zustandText(z), meldung_);
  protokoll_.schreibe(log);
}

const char* Schranke::meldung() {
  if (zustand_ != Zustand::BEREIT) return meldung_;
  if (!einfahrt_) return MELDUNG_VORFAHREN;
  int frei = kasse_.freiePlaetze();
  if (frei < 0) return MELDUNG_STOERUNG;
  if (frei == 0) return MELDUNG_BESETZT;                                     // AK 5.3
  return MELDUNG_WILLKOMMEN;
}

const char* Schranke::typ() const { return zustand_ == Zustand::BEREIT ? TYP_INFO : typ_; }

// Kennzeichen von der Kamera (manuell=false) oder vom Personal (manuell=true)
// verarbeiten. Gibt false zurueck, wenn das Kennzeichen ungueltig ist.
bool Schranke::verarbeite(const char* eingabe, bool manuell) {
  char kz[KZ_LAENGE];
  if (!normalisiereKennzeichen(eingabe, kz, sizeof(kz))) {
    // AK 2.2 / AK 6.1: Schranke bleibt zu, Hinweis auf die Hilfe-Taste
    if (!manuell) melde(Zustand::NICHT_ERKANNT, MELDUNG_NICHT_ERKANNT, TYP_FEHLER);
    return false;
  }
  strncpy(kz_, kz, sizeof(kz_) - 1);

  if (einfahrt_) verarbeiteEinfahrt(kz, manuell);
  else           verarbeiteAusfahrt(kz);
  return true;
}

void Schranke::verarbeiteEinfahrt(const char* kz, bool manuell) {
  char text[sizeof(meldung_)];
  switch (kasse_.einfahren(kz, manuell)) {
    case Einfahrt::OK:                                                     // AK 1.2, 2.1
      snprintf(text, sizeof(text), "%s – bitte einfahren", kz);
      melde(Zustand::OFFEN, text, TYP_OK);
      break;
    case Einfahrt::BEREITS_IM_PARKHAUS:                                    // TF-08
      snprintf(text, sizeof(text), "%s ist bereits im Parkhaus – bitte Hilfe-Taste drücken", kz);
      melde(Zustand::GESPERRT, text, TYP_FEHLER);
      break;
    case Einfahrt::VOLL:                                                   // AK 5.3
      melde(Zustand::GESPERRT, MELDUNG_BESETZT, TYP_FEHLER);
      break;
    case Einfahrt::NICHT_ERREICHBAR:                                       // sicherer Zustand
      melde(Zustand::GESPERRT, MELDUNG_STOERUNG, TYP_FEHLER);
      break;
  }
}

// Ausfahrt nur, wenn die Kasse "bezahlt" meldet (AK 4.1)
void Schranke::verarbeiteAusfahrt(const char* kz) {
  char text[sizeof(meldung_)];
  switch (kasse_.bezahlstatus(kz, nullptr)) {
    case Bezahlstatus::UNBEKANNT:                                          // TF-15 (F-04)
      melde(Zustand::GESPERRT, MELDUNG_UNBEKANNT, TYP_FEHLER);
      break;
    case Bezahlstatus::NICHT_BEZAHLT:                                      // AK 4.3, TF-07a, TF-14
      melde(Zustand::GESPERRT, MELDUNG_NICHT_BEZAHLT, TYP_FEHLER);
      break;
    case Bezahlstatus::BEZAHLT:                                            // AK 4.2
      // Bezahlung ist bestaetigt: Schranke oeffnet auch, wenn das Austragen
      // scheitert (Fahrer nicht festhalten), die Stoerung wird protokolliert.
      if (!kasse_.ausfahren(kz)) protokoll_.schreibe("Warnung: Fahrzeug konnte nicht ausgetragen werden");
      snprintf(text, sizeof(text), "%s – gute Fahrt!", kz);
      melde(Zustand::OFFEN, text, TYP_OK);
      break;
    case Bezahlstatus::NICHT_ERREICHBAR:                                   // TF-16
      melde(Zustand::GESPERRT, MELDUNG_STOERUNG, TYP_FEHLER);
      break;
  }
}

Antwort Schranke::kamera(const char* eingabe) {
  if (zustand_ == Zustand::OFFEN) return {false, MELDUNG_ERST_DURCHFAHREN};
  verarbeite(eingabe, false);
  return {zustand_ == Zustand::OFFEN, meldung_};
}

Antwort Schranke::hilfe() {
  if (zustand_ != Zustand::OFFEN && zustand_ != Zustand::HILFE)
    melde(Zustand::HILFE, MELDUNG_HILFE, TYP_INFO);
  return {zustand_ == Zustand::HILFE, meldung_};
}

Antwort Schranke::manuell(const char* eingabe) {
  if (zustand_ == Zustand::OFFEN) return {false, MELDUNG_SCHON_OFFEN};
  if (!verarbeite(eingabe, true)) return {false, MELDUNG_UNGUELTIG};
  return {zustand_ == Zustand::OFFEN, meldung_};
}

Antwort Schranke::hilfeBeenden() {
  if (zustand_ != Zustand::OFFEN) zuruecksetzen();
  return {true, ""};
}

Antwort Schranke::durchfahrt() {
  bool warOffen = zustand_ == Zustand::OFFEN;
  if (warOffen) zuruecksetzen();
  return {warOffen, warOffen ? MELDUNG_GESCHLOSSEN : MELDUNG_NICHT_OFFEN};
}

void Schranke::tick() {
  if (zustand_ == Zustand::GESPERRT && uhr_.laufzeitMs() - seit_ > GESPERRT_ANZEIGE_MS)
    zuruecksetzen();
}
