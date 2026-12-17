#include "http_kasse.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "json.h"

namespace {

bool gleich(const char* a, const char* b) { return strcmp(a, b) == 0; }

// Netzwerkfehler -> Grund; true, wenn eine HTTP-Antwort vorliegt
bool hatAntwort(const HttpAntwort& a, const char*& grund) {
  if (a.fehler == HttpFehler::TIMEOUT)          { grund = GRUND_TIMEOUT; return false; }
  if (a.fehler == HttpFehler::NICHT_ERREICHBAR) { grund = GRUND_NICHT_ERREICHBAR; return false; }
  return true;
}

bool istNichtNegativeGanzzahl(const JsonFeld* f) {
  if (!f || f->typ != JsonTyp::ZAHL) return false;
  for (const char* p = f->wert; *p; p++) if (*p < '0' || *p > '9') return false;
  return true;
}

bool istString(const JsonFeld* f, const char* wert) {
  return f && f->typ == JsonTyp::STRING && gleich(f->wert, wert);
}

// Fehlerantwort {"fehler":"<code>"} mit dem erwarteten Statuscode?
bool istFehler(const HttpAntwort& a, int status, const char* code) {
  if (a.status != status) return false;
  JsonObjekt json;
  return leseJson(a.body, json) && istString(json.feld("fehler"), code);
}

// 200 mit gueltigem JSON, das zum Kennzeichen kz gehoert (kz == nullptr: nicht pruefen)
bool leseErfolg(const HttpAntwort& a, const char* kz, JsonObjekt& json, const char*& grund) {
  if (a.status != 200) { grund = GRUND_STATUS; return false; }
  if (!leseJson(a.body, json)) { grund = GRUND_KEIN_JSON; return false; }
  if (kz) {
    const JsonFeld* f = json.feld("kz");
    if (!f || f->typ != JsonTyp::STRING) { grund = GRUND_FELD_FEHLT; return false; }
    if (!gleich(f->wert, kz)) { grund = GRUND_FALSCHES_KZ; return false; }
  }
  return true;
}

}  // namespace

// ---------------------------------------------------------------------------
// Auswertung
// ---------------------------------------------------------------------------
Bezahlstatus werteBezahltAus(const HttpAntwort& a, const char* kz, uint32_t* gebuehr, const char*& grund) {
  grund = nullptr;
  if (!hatAntwort(a, grund)) return Bezahlstatus::NICHT_ERREICHBAR;
  if (istFehler(a, 404, "unbekannt")) return Bezahlstatus::UNBEKANNT;   // 404 ohne JSON = falsche URL

  JsonObjekt json;
  if (!leseErfolg(a, kz, json, grund)) return Bezahlstatus::NICHT_ERREICHBAR;
  const JsonFeld* bezahlt = json.feld("bezahlt");
  if (!bezahlt || bezahlt->typ != JsonTyp::BOOL) {                      // "true" (String) ist ungueltig
    grund = GRUND_FELD_FEHLT;
    return Bezahlstatus::NICHT_ERREICHBAR;
  }
  const JsonFeld* g = json.feld("gebuehr");
  if (gebuehr && istNichtNegativeGanzzahl(g)) *gebuehr = strtoul(g->wert, nullptr, 10);
  return gleich(bezahlt->wert, "true") ? Bezahlstatus::BEZAHLT : Bezahlstatus::NICHT_BEZAHLT;
}

int werteFreiAus(const HttpAntwort& a, const char*& grund) {
  grund = nullptr;
  if (!hatAntwort(a, grund)) return -1;
  JsonObjekt json;
  if (!leseErfolg(a, nullptr, json, grund)) return -1;
  const JsonFeld* f = json.feld("frei");
  if (!istNichtNegativeGanzzahl(f)) { grund = GRUND_FELD_FEHLT; return -1; }
  return atoi(f->wert);
}

Einfahrt werteEinfahrtAus(const HttpAntwort& a, const char* kz, const char*& grund) {
  grund = nullptr;
  if (!hatAntwort(a, grund)) return Einfahrt::NICHT_ERREICHBAR;
  if (istFehler(a, 409, "bereits_im_parkhaus")) return Einfahrt::BEREITS_IM_PARKHAUS;
  if (istFehler(a, 409, "voll")) return Einfahrt::VOLL;
  JsonObjekt json;
  if (!leseErfolg(a, kz, json, grund)) return Einfahrt::NICHT_ERREICHBAR;
  return Einfahrt::OK;
}

bool werteAusfahrtAus(const HttpAntwort& a, const char* kz, const char*& grund) {
  grund = nullptr;
  if (!hatAntwort(a, grund)) return false;
  JsonObjekt json;
  if (!leseErfolg(a, kz, json, grund)) return false;
  const JsonFeld* f = json.feld("ausgefahren");
  if (!f || f->typ != JsonTyp::BOOL || !gleich(f->wert, "true")) { grund = GRUND_FELD_FEHLT; return false; }
  return true;
}

bool kodiereUrl(const char* text, char* ziel, size_t groesse) {
  static const char HEX[] = "0123456789ABCDEF";
  size_t n = 0;
  for (const unsigned char* p = (const unsigned char*)text; *p; p++) {
    unsigned char c = *p;
    bool frei = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ||
                c == '_' || c == '.' || c == '~';
    if (frei) {
      if (n + 1 >= groesse) return false;
      ziel[n++] = (char)c;
    } else {
      if (n + 3 >= groesse) return false;
      ziel[n++] = '%';
      ziel[n++] = HEX[c >> 4];
      ziel[n++] = HEX[c & 0x0F];
    }
  }
  ziel[n] = '\0';
  return true;
}

// ---------------------------------------------------------------------------
// HttpKasse
// ---------------------------------------------------------------------------
HttpAntwort HttpKasse::getMitWiederholung(const char* pfad) {
  HttpAntwort a = http_.anfrage("GET", pfad, nullptr);
  if (a.fehler != HttpFehler::KEINER) a = http_.anfrage("GET", pfad, nullptr);   // genau 1 Wiederholung
  return a;
}

void HttpKasse::protokolliere(const char* aktion, const HttpAntwort& a, const char* grund) {
  if (!grund) return;
  char text[120];
  if (a.fehler == HttpFehler::KEINER)
    snprintf(text, sizeof(text), "Kasse %s: Stoerung (%s, HTTP %d)", aktion, grund, a.status);
  else
    snprintf(text, sizeof(text), "Kasse %s: Stoerung (%s)", aktion, grund);
  protokoll_.schreibe(text);
}

int HttpKasse::freiePlaetze() {
  HttpAntwort a = getMitWiederholung("/api/v1/frei");
  const char* grund;
  int frei = werteFreiAus(a, grund);
  protokolliere("frei", a, grund);
  return frei;
}

Bezahlstatus HttpKasse::bezahlstatus(const char* kz, uint32_t* gebuehrRappen) {
  char kodiert[3 * 16];
  char pfad[80];
  if (!kodiereUrl(kz, kodiert, sizeof(kodiert))) return Bezahlstatus::NICHT_ERREICHBAR;
  snprintf(pfad, sizeof(pfad), "/api/v1/bezahlt?kz=%s", kodiert);

  HttpAntwort a = getMitWiederholung(pfad);
  const char* grund;
  Bezahlstatus s = werteBezahltAus(a, kz, gebuehrRappen, grund);
  protokolliere("bezahlt", a, grund);
  return s;
}

Einfahrt HttpKasse::einfahren(const char* kz, bool manuell) {
  char body[64];
  snprintf(body, sizeof(body), "{\"kz\":\"%s\",\"manuell\":%s}", kz, manuell ? "true" : "false");
  HttpAntwort a = http_.anfrage("POST", "/api/v1/einfahrt", body);    // keine Wiederholung
  const char* grund;
  Einfahrt e = werteEinfahrtAus(a, kz, grund);
  protokolliere("einfahrt", a, grund);
  return e;
}

bool HttpKasse::ausfahren(const char* kz) {
  char body[48];
  snprintf(body, sizeof(body), "{\"kz\":\"%s\"}", kz);
  HttpAntwort a = http_.anfrage("POST", "/api/v1/ausfahrt", body);    // keine Wiederholung
  const char* grund;
  bool ok = werteAusfahrtAus(a, kz, grund);
  protokolliere("ausfahrt", a, grund);
  return ok;
}
