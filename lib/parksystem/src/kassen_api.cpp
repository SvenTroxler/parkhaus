#include "kassen_api.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "json.h"
#include "kennzeichen.h"

// Laengere Eingaben werden nicht erst normalisiert (Schutz vor sehr langen Kennzeichen)
static const size_t KZ_MAX_EINGABE = 32;

namespace {

bool beginntMit(const char* text, const char* anfang) {
  return strncmp(text, anfang, strlen(anfang)) == 0;
}

bool gleich(const char* a, const char* b) { return strcmp(a, b) == 0; }

const char* jsonBool(bool wert) { return wert ? "true" : "false"; }

ApiAntwort fehler(int status, const char* code, const char* text) {
  ApiAntwort a;
  a.status = status;
  snprintf(a.body, sizeof(a.body), "{\"fehler\":\"%s\",\"text\":\"%s\"}", code, text);
  return a;
}

ApiAntwort methodeNichtErlaubt(const char* erlaubt) {
  ApiAntwort a = fehler(405, "methode", "Methode nicht erlaubt");
  a.allow = erlaubt;
  return a;
}

bool nurLeerzeichen(const char* text) {
  for (const char* p = text; *p; p++) if (*p != ' ') return false;
  return true;
}

// Kennzeichen pruefen und normalisieren. false -> antwort enthaelt den Fehler (400).
bool pruefeKz(const char* eingabe, char* kz, ApiAntwort& antwort) {
  if (!eingabe || nurLeerzeichen(eingabe)) {
    antwort = fehler(400, "kz_fehlt", "Kennzeichen fehlt oder ist leer");
    return false;
  }
  if (strlen(eingabe) > KZ_MAX_EINGABE || !normalisiereKennzeichen(eingabe, kz, KZ_LAENGE)) {
    antwort = fehler(400, "kz_ungueltig", "Kennzeichen ungueltig, Format z.B. ZH 123456");
    return false;
  }
  return true;
}

bool istJson(const char* contentType) {
  // "application/json" oder "application/json; charset=utf-8", Gross-/Kleinschreibung egal
  const char* soll = "application/json";
  size_t n = strlen(soll);
  for (size_t i = 0; i < n; i++) {
    char c = contentType[i];
    if (c >= 'A' && c <= 'Z') c = c - 'A' + 'a';
    if (c != soll[i]) return false;
  }
  return contentType[n] == '\0' || contentType[n] == ';' || contentType[n] == ' ';
}

// Body eines POST mit {"kz": "...", ...} lesen. false -> antwort enthaelt den Fehler.
bool leseKzBody(IAnfrage& a, JsonObjekt& json, char* kz, ApiAntwort& antwort) {
  if (!istJson(a.contentType())) {
    antwort = fehler(415, "content_type", "Content-Type muss application/json sein");
    return false;
  }
  if (strlen(a.body()) > API_MAX_BODY) {
    antwort = fehler(413, "zu_gross", "Request-Body zu gross");
    return false;
  }
  if (!leseJson(a.body(), json)) {
    antwort = fehler(400, "json_ungueltig", "Request-Body ist kein gueltiges JSON-Objekt");
    return false;
  }
  const JsonFeld* f = json.feld("kz");
  if (!f || f->typ == JsonTyp::NULL_WERT) return pruefeKz(nullptr, kz, antwort);
  if (f->typ != JsonTyp::STRING) {
    antwort = fehler(400, "kz_ungueltig", "Kennzeichen muss ein String sein");
    return false;
  }
  return pruefeKz(f->wert, kz, antwort);
}

}  // namespace

bool KassenApi::zustaendig(const char* pfad) {
  return beginntMit(pfad, "/api/v1/") || gleich(pfad, API_PFAD_ZAHLEN) || gleich(pfad, API_PFAD_TEST_ZEIT);
}

ApiAntwort KassenApi::bearbeite(IAnfrage& a) {
  const char* pfad = a.pfad();
  if (gleich(pfad, API_PFAD_BEZAHLT))  return bezahlt(a);
  if (gleich(pfad, API_PFAD_FREI))     return frei(a);
  if (gleich(pfad, API_PFAD_EINFAHRT)) return einfahrt(a);
  if (gleich(pfad, API_PFAD_AUSFAHRT)) return ausfahrt(a);
  if (testmodus_ && gleich(pfad, API_PFAD_RESET))     return reset(a);
  if (gleich(pfad, API_PFAD_ZAHLEN))                  return zahlen(a);
  if (testmodus_ && gleich(pfad, API_PFAD_TEST_ZEIT)) return testEinfahrtszeit(a);
  return fehler(404, "nicht_gefunden", "Unbekannte URL");
}

// GET /api/v1/bezahlt?kz=ZH%20123456
ApiAntwort KassenApi::bezahlt(IAnfrage& a) {
  if (!gleich(a.methode(), "GET")) return methodeNichtErlaubt("GET");
  ApiAntwort antwort;
  char kz[KZ_LAENGE];
  if (!pruefeKz(a.parameter("kz"), kz, antwort)) return antwort;

  uint32_t gebuehr = 0;
  Bezahlstatus status = kasse_.bezahlstatus(kz, &gebuehr);
  if (status == Bezahlstatus::UNBEKANNT) return fehler(404, "unbekannt", "Fahrzeug nicht im Parkhaus");

  snprintf(antwort.body, sizeof(antwort.body), "{\"kz\":\"%s\",\"bezahlt\":%s,\"gebuehr\":%lu}", kz,
           jsonBool(status == Bezahlstatus::BEZAHLT), (unsigned long)gebuehr);
  return antwort;
}

// GET /api/v1/frei
ApiAntwort KassenApi::frei(IAnfrage& a) {
  if (!gleich(a.methode(), "GET")) return methodeNichtErlaubt("GET");
  ApiAntwort antwort;
  snprintf(antwort.body, sizeof(antwort.body), "{\"frei\":%d,\"kapazitaet\":%d}", kasse_.freiePlaetze(),
           KAPAZITAET);
  return antwort;
}

// POST /api/v1/einfahrt  {"kz":"ZH 123456","manuell":false}
ApiAntwort KassenApi::einfahrt(IAnfrage& a) {
  if (!gleich(a.methode(), "POST")) return methodeNichtErlaubt("POST");
  ApiAntwort antwort;
  JsonObjekt json;
  char kz[KZ_LAENGE];
  if (!leseKzBody(a, json, kz, antwort)) return antwort;

  bool manuell = false;
  const JsonFeld* m = json.feld("manuell");
  if (m) {
    if (m->typ != JsonTyp::BOOL) return fehler(400, "manuell_ungueltig", "manuell muss true oder false sein");
    manuell = gleich(m->wert, "true");
  }

  switch (kasse_.einfahren(kz, manuell)) {
    case Einfahrt::OK:
      snprintf(antwort.body, sizeof(antwort.body), "{\"kz\":\"%s\",\"manuell\":%s,\"frei\":%d}", kz,
               jsonBool(manuell), kasse_.freiePlaetze());
      return antwort;
    case Einfahrt::BEREITS_IM_PARKHAUS:
      return fehler(409, "bereits_im_parkhaus", "Fahrzeug ist bereits im Parkhaus");
    case Einfahrt::VOLL:
      return fehler(409, "voll", "Parkhaus voll");
    default:
      return fehler(500, "intern", "Interner Fehler");
  }
}

// POST /api/v1/ausfahrt  {"kz":"ZH 123456"}
ApiAntwort KassenApi::ausfahrt(IAnfrage& a) {
  if (!gleich(a.methode(), "POST")) return methodeNichtErlaubt("POST");
  ApiAntwort antwort;
  JsonObjekt json;
  char kz[KZ_LAENGE];
  if (!leseKzBody(a, json, kz, antwort)) return antwort;

  switch (kasse_.bezahlstatus(kz, nullptr)) {
    case Bezahlstatus::UNBEKANNT:     return fehler(404, "unbekannt", "Fahrzeug nicht im Parkhaus");
    case Bezahlstatus::NICHT_BEZAHLT: return fehler(409, "nicht_bezahlt", "Parkgebuehr nicht bezahlt");
    default: break;
  }
  kasse_.ausfahren(kz);
  snprintf(antwort.body, sizeof(antwort.body), "{\"kz\":\"%s\",\"ausgefahren\":true,\"frei\":%d}", kz,
           kasse_.freiePlaetze());
  return antwort;
}

// POST /api/v1/test/reset  (nur Testmodus): leeres Parkhaus
ApiAntwort KassenApi::reset(IAnfrage& a) {
  if (!gleich(a.methode(), "POST")) return methodeNichtErlaubt("POST");
  kasse_.leeren();
  ApiAntwort antwort;
  snprintf(antwort.body, sizeof(antwort.body), "{\"ok\":true,\"frei\":%d}", kasse_.freiePlaetze());
  return antwort;
}

// ---------------------------------------------------------------------------
// Bestehende Schnittstelle der Kassen-Weboberflaeche (unveraendertes Verhalten:
// Status 200, Fehler als {"ok":false,"grund":...}). Neu: nur noch POST erlaubt,
// vorher hat auch ein GET (z.B. ein Link oder Prefetch des Browsers) bezahlt.
// ---------------------------------------------------------------------------

// POST /api/zahlen?kz=..&art=kreditkarte|twint&ergebnis=ok|fehler  (US3)
ApiAntwort KassenApi::zahlen(IAnfrage& a) {
  if (!gleich(a.methode(), "POST")) return methodeNichtErlaubt("POST");
  ApiAntwort antwort;
  uint32_t betrag = 0;
  KassenErgebnis e = kasse_.zahlen(a.parameter("kz"), a.parameter("art"), gleich(a.parameter("ergebnis"), "ok"),
                                   &betrag);
  if (e != KassenErgebnis::OK)
    snprintf(antwort.body, sizeof(antwort.body), "{\"ok\":false,\"grund\":\"%s\"}", grund(e));
  else
    snprintf(antwort.body, sizeof(antwort.body), "{\"ok\":true,\"betrag\":%lu}", (unsigned long)betrag);
  return antwort;
}

// POST /api/test/einfahrtszeit?kz=..&minuten=..  (Testmodus, TF-09, TF-20)
ApiAntwort KassenApi::testEinfahrtszeit(IAnfrage& a) {
  if (!gleich(a.methode(), "POST")) return methodeNichtErlaubt("POST");
  ApiAntwort antwort;
  uint32_t minuten = strtoul(a.parameter("minuten"), nullptr, 10);
  KassenErgebnis e = kasse_.setzeEinfahrtszeit(a.parameter("kz"), minuten);
  if (e != KassenErgebnis::OK)
    snprintf(antwort.body, sizeof(antwort.body), "{\"ok\":false,\"grund\":\"%s\"}", grund(e));
  else
    snprintf(antwort.body, sizeof(antwort.body), "{\"ok\":true}");
  return antwort;
}
