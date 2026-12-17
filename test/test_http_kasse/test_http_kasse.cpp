// Tests der Client-Seite der Kassen-Schnittstelle (A07-01): Schranke -> Kasse ueber HTTP.
// Spezifikation: docs/schnittstelle-kasse.md, Testfaelle C-01 ... C-49.
//
// Abhaengigkeiten:
//   IHttpClient       -> StubHttpClient (Antworten der Kasse vorgegeben, Anfragen aufgezeichnet)
//   IProtokoll        -> MerkProtokoll  (wurde die Stoerung protokolliert?)
//   ISchrankenAntrieb -> MockAntrieb    (Schranke offen / zu?)
//   IUhr              -> FakeUhr        (15 s Anzeigedauer ohne Warten)
//
// Teil 1 testet die Auswertung allein (reine Funktionen, ohne Netzwerk),
// Teil 2 den Aufbau der Anfragen und die Wiederholungsregel,
// Teil 3 das Verhalten der Schranke mit HttpKasse.

#include <unity.h>
#include <stdio.h>
#include <string.h>
#include "http_kasse.h"
#include "schranke.h"
#include "../doubles/doubles.h"

static const char* KZ = "ZH 123456";

static StubHttpClient* http;
static MerkProtokoll* protokoll;
static HttpKasse* kasse;
static MockAntrieb* antrieb;
static FakeUhr* uhr;
static Schranke* ein;
static Schranke* aus;

void setUp() {
  http = new StubHttpClient();
  protokoll = new MerkProtokoll();
  kasse = new HttpKasse(*http, *protokoll);
  antrieb = new MockAntrieb();
  uhr = new FakeUhr();
  ein = new Schranke("ein", true, *antrieb, *kasse, *uhr, *protokoll);
  aus = new Schranke("aus", false, *antrieb, *kasse, *uhr, *protokoll);
  ein->start();
  aus->start();
  antrieb->zuruecksetzen();
  protokoll->leeren();
}

void tearDown() {
  delete aus;
  delete ein;
  delete uhr;
  delete antrieb;
  delete kasse;
  delete protokoll;
  delete http;
}

// Tatsaechliches Ergebnis ins Testprotokoll schreiben (erscheint mit pio test -v)
#define BERICHT(...)                                \
  do {                                              \
    char _b[200];                                   \
    snprintf(_b, sizeof(_b), __VA_ARGS__);          \
    TEST_MESSAGE(_b);                               \
  } while (0)

static const char* text(Bezahlstatus s) {
  switch (s) {
    case Bezahlstatus::UNBEKANNT:        return "UNBEKANNT";
    case Bezahlstatus::NICHT_BEZAHLT:    return "NICHT_BEZAHLT";
    case Bezahlstatus::BEZAHLT:          return "BEZAHLT";
    case Bezahlstatus::NICHT_ERREICHBAR: return "STOERUNG";
  }
  return "?";
}

static const char* text(Einfahrt e) {
  switch (e) {
    case Einfahrt::OK:                  return "OK";
    case Einfahrt::BEREITS_IM_PARKHAUS: return "BEREITS_IM_PARKHAUS";
    case Einfahrt::VOLL:                return "VOLL";
    case Einfahrt::NICHT_ERREICHBAR:    return "STOERUNG";
  }
  return "?";
}

// Bezahlstatus fuer eine einzelne Antwort der Kasse auswerten
static Bezahlstatus bezahlt(const HttpAntwort& a, const char** grund = nullptr, uint32_t* gebuehr = nullptr) {
  const char* g;
  Bezahlstatus s = werteBezahltAus(a, KZ, gebuehr, g);
  if (grund) *grund = g;
  return s;
}

// ===========================================================================
// Teil 1: Auswertung der Antwort auf GET /api/v1/bezahlt
// ===========================================================================
void test_C01_bezahlt_true() {
  uint32_t gebuehr = 0;
  Bezahlstatus s = bezahlt(httpAntwort(200, "{\"kz\":\"ZH 123456\",\"bezahlt\":true,\"gebuehr\":400}"), nullptr, &gebuehr);
  BERICHT("%s, gebuehr=%lu", text(s), (unsigned long)gebuehr);
  TEST_ASSERT_TRUE(s == Bezahlstatus::BEZAHLT);
  TEST_ASSERT_EQUAL_UINT32(400, gebuehr);
}

void test_C02_bezahlt_false() {
  Bezahlstatus s = bezahlt(httpAntwort(200, "{\"kz\":\"ZH 123456\",\"bezahlt\":false,\"gebuehr\":200}"));
  BERICHT("%s", text(s));
  TEST_ASSERT_TRUE(s == Bezahlstatus::NICHT_BEZAHLT);
}

void test_C03_404_unbekannt() {
  Bezahlstatus s = bezahlt(httpAntwort(404, "{\"fehler\":\"unbekannt\",\"text\":\"Fahrzeug nicht im Parkhaus\"}"));
  BERICHT("%s", text(s));
  TEST_ASSERT_TRUE(s == Bezahlstatus::UNBEKANNT);
}

void test_C04_400_bad_request() {
  const char* grund;
  Bezahlstatus s = bezahlt(httpAntwort(400, "{\"fehler\":\"kz_ungueltig\",\"text\":\"...\"}"), &grund);
  BERICHT("%s (%s)", text(s), grund);
  TEST_ASSERT_TRUE(s == Bezahlstatus::NICHT_ERREICHBAR);
  TEST_ASSERT_EQUAL_STRING(GRUND_STATUS, grund);
}

void test_C05_404_ohne_json_ist_nicht_unbekannt() {
  // z.B. falsche URL: der WebServer antwortet mit text/plain "Nicht gefunden".
  // Das darf NICHT als "Fahrzeug unbekannt" gelten.
  const char* grund;
  Bezahlstatus s = bezahlt(httpAntwort(404, "Nicht gefunden"), &grund);
  BERICHT("%s (%s)", text(s), grund);
  TEST_ASSERT_TRUE(s == Bezahlstatus::NICHT_ERREICHBAR);
  s = bezahlt(httpAntwort(404, "{\"fehler\":\"nicht_gefunden\",\"text\":\"Unbekannte URL\"}"));
  TEST_ASSERT_TRUE(s == Bezahlstatus::NICHT_ERREICHBAR);
}

void test_C06_500_serverfehler() {
  const char* grund;
  Bezahlstatus s = bezahlt(httpAntwort(500, "{\"fehler\":\"intern\",\"text\":\"...\"}"), &grund);
  BERICHT("%s (%s)", text(s), grund);
  TEST_ASSERT_TRUE(s == Bezahlstatus::NICHT_ERREICHBAR);
  TEST_ASSERT_TRUE(bezahlt(httpAntwort(503, "")) == Bezahlstatus::NICHT_ERREICHBAR);
}

void test_C07_kein_gueltiges_json() {
  const char* bodies[] = {"OK", "", "<html>bezahlt</html>", "{\"kz\":\"ZH 123456\",\"bezahlt\":true",
                          "{\"kz\":\"ZH 123456\",\"bezahlt\":tru}"};
  for (const char* b : bodies) {
    const char* grund;
    Bezahlstatus s = bezahlt(httpAntwort(200, b), &grund);
    TEST_ASSERT_TRUE_MESSAGE(s == Bezahlstatus::NICHT_ERREICHBAR, b);
    TEST_ASSERT_EQUAL_STRING(GRUND_KEIN_JSON, grund);
  }
  BERICHT("5 kaputte Bodies -> STOERUNG (%s)", GRUND_KEIN_JSON);
}

void test_C08_feld_bezahlt_fehlt() {
  const char* grund;
  Bezahlstatus s = bezahlt(httpAntwort(200, "{\"kz\":\"ZH 123456\",\"gebuehr\":200}"), &grund);
  BERICHT("%s (%s)", text(s), grund);
  TEST_ASSERT_TRUE(s == Bezahlstatus::NICHT_ERREICHBAR);
  TEST_ASSERT_EQUAL_STRING(GRUND_FELD_FEHLT, grund);
  TEST_ASSERT_TRUE(bezahlt(httpAntwort(200, "{\"bezahlt\":true}")) == Bezahlstatus::NICHT_ERREICHBAR);  // kz fehlt
}

void test_C09_bezahlt_als_string() {
  // "true" (String) statt true (Boolean) darf die Schranke NICHT oeffnen
  const char* grund;
  Bezahlstatus s = bezahlt(httpAntwort(200, "{\"kz\":\"ZH 123456\",\"bezahlt\":\"true\"}"), &grund);
  BERICHT("%s (%s)", text(s), grund);
  TEST_ASSERT_TRUE(s == Bezahlstatus::NICHT_ERREICHBAR);
}

void test_C10_bezahlt_als_zahl_oder_null() {
  TEST_ASSERT_TRUE(bezahlt(httpAntwort(200, "{\"kz\":\"ZH 123456\",\"bezahlt\":1}")) == Bezahlstatus::NICHT_ERREICHBAR);
  TEST_ASSERT_TRUE(bezahlt(httpAntwort(200, "{\"kz\":\"ZH 123456\",\"bezahlt\":null}")) == Bezahlstatus::NICHT_ERREICHBAR);
  BERICHT("bezahlt:1 und bezahlt:null -> STOERUNG");
}

void test_C11_antwort_fuer_anderes_kennzeichen() {
  const char* grund;
  Bezahlstatus s = bezahlt(httpAntwort(200, "{\"kz\":\"LU 4711\",\"bezahlt\":true,\"gebuehr\":0}"), &grund);
  BERICHT("%s (%s)", text(s), grund);
  TEST_ASSERT_TRUE(s == Bezahlstatus::NICHT_ERREICHBAR);
  TEST_ASSERT_EQUAL_STRING(GRUND_FALSCHES_KZ, grund);
}

void test_C12_timeout_und_nicht_erreichbar() {
  const char* grund;
  Bezahlstatus s = bezahlt(netzFehler(HttpFehler::TIMEOUT), &grund);
  TEST_ASSERT_TRUE(s == Bezahlstatus::NICHT_ERREICHBAR);
  TEST_ASSERT_EQUAL_STRING(GRUND_TIMEOUT, grund);
  s = bezahlt(netzFehler(HttpFehler::NICHT_ERREICHBAR), &grund);
  TEST_ASSERT_TRUE(s == Bezahlstatus::NICHT_ERREICHBAR);
  TEST_ASSERT_EQUAL_STRING(GRUND_NICHT_ERREICHBAR, grund);
  BERICHT("Timeout -> STOERUNG (%s), keine Verbindung -> STOERUNG (%s)", GRUND_TIMEOUT, GRUND_NICHT_ERREICHBAR);
}

void test_C13_optionale_felder_und_zusatzfelder() {
  // gebuehr fehlt / Zusatzfeld / andere Reihenfolge / Leerzeichen: trotzdem gueltig
  uint32_t gebuehr = 999;
  Bezahlstatus s = bezahlt(httpAntwort(200, " { \"bezahlt\" : true , \"neu\":[1], \"kz\":\"ZH 123456\" } "), nullptr, &gebuehr);
  // Zusatzfeld mit Array -> unser flacher JSON-Leser lehnt ab (dokumentierte Einschraenkung)
  TEST_ASSERT_TRUE(s == Bezahlstatus::NICHT_ERREICHBAR);
  s = bezahlt(httpAntwort(200, " { \"bezahlt\" : true , \"neu\":\"x\", \"kz\":\"ZH 123456\" } "), nullptr, &gebuehr);
  BERICHT("ohne gebuehr, mit Zusatzfeld -> %s, gebuehr unveraendert=%lu", text(s), (unsigned long)gebuehr);
  TEST_ASSERT_TRUE(s == Bezahlstatus::BEZAHLT);
  TEST_ASSERT_EQUAL_UINT32(999, gebuehr);
}

// ===========================================================================
// Teil 2: Anfragen und Wiederholung
// ===========================================================================
void test_C20_anfrage_bezahlt_url_kodiert() {
  http->antworte(httpAntwort(200, "{\"kz\":\"ZH 123456\",\"bezahlt\":true,\"gebuehr\":0}"));
  kasse->bezahlstatus(KZ, nullptr);
  BERICHT("%s %s (Body: %s)", http->anfragen[0].methode, http->anfragen[0].pfad, http->anfragen[0].mitBody ? "ja" : "nein");
  TEST_ASSERT_EQUAL_INT(1, http->anzahlAnfragen);
  TEST_ASSERT_EQUAL_STRING("GET", http->anfragen[0].methode);
  TEST_ASSERT_EQUAL_STRING("/api/v1/bezahlt?kz=ZH%20123456", http->anfragen[0].pfad);
  TEST_ASSERT_FALSE(http->anfragen[0].mitBody);
}

void test_C21_anfrage_einfahrt_json_body() {
  http->antworte(httpAntwort(200, "{\"kz\":\"ZH 123456\",\"manuell\":true,\"frei\":2}"));
  Einfahrt e = kasse->einfahren(KZ, true);
  BERICHT("%s %s %s -> %s", http->anfragen[0].methode, http->anfragen[0].pfad, http->anfragen[0].body, text(e));
  TEST_ASSERT_TRUE(e == Einfahrt::OK);
  TEST_ASSERT_EQUAL_STRING("POST", http->anfragen[0].methode);
  TEST_ASSERT_EQUAL_STRING("/api/v1/einfahrt", http->anfragen[0].pfad);
  TEST_ASSERT_EQUAL_STRING("{\"kz\":\"ZH 123456\",\"manuell\":true}", http->anfragen[0].body);
}

void test_C22_anfrage_ausfahrt_json_body() {
  http->antworte(httpAntwort(200, "{\"kz\":\"ZH 123456\",\"ausgefahren\":true,\"frei\":3}"));
  bool ok = kasse->ausfahren(KZ);
  BERICHT("%s %s %s -> %s", http->anfragen[0].methode, http->anfragen[0].pfad, http->anfragen[0].body, ok ? "true" : "false");
  TEST_ASSERT_TRUE(ok);
  TEST_ASSERT_EQUAL_STRING("POST", http->anfragen[0].methode);
  TEST_ASSERT_EQUAL_STRING("/api/v1/ausfahrt", http->anfragen[0].pfad);
  TEST_ASSERT_EQUAL_STRING("{\"kz\":\"ZH 123456\"}", http->anfragen[0].body);
}

void test_C23_get_timeout_wird_einmal_wiederholt() {
  http->antworte(netzFehler(HttpFehler::TIMEOUT));
  http->antworte(httpAntwort(200, "{\"kz\":\"ZH 123456\",\"bezahlt\":true,\"gebuehr\":0}"));
  Bezahlstatus s = kasse->bezahlstatus(KZ, nullptr);
  BERICHT("%d Anfragen -> %s", http->anzahlAnfragen, text(s));
  TEST_ASSERT_EQUAL_INT(2, http->anzahlAnfragen);
  TEST_ASSERT_TRUE(s == Bezahlstatus::BEZAHLT);
}

void test_C24_get_hoechstens_eine_wiederholung() {
  http->antworte(netzFehler(HttpFehler::TIMEOUT));   // bleibt fuer alle weiteren Anfragen
  Bezahlstatus s = kasse->bezahlstatus(KZ, nullptr);
  BERICHT("%d Anfragen -> %s, Protokoll: %s", http->anzahlAnfragen, text(s), protokoll->alles);
  TEST_ASSERT_EQUAL_INT(2, http->anzahlAnfragen);
  TEST_ASSERT_TRUE(s == Bezahlstatus::NICHT_ERREICHBAR);
  TEST_ASSERT_TRUE(protokoll->enthaelt("Stoerung (Timeout)"));
}

void test_C25_http_fehler_wird_nicht_wiederholt() {
  http->antworte(httpAntwort(500, "{\"fehler\":\"intern\",\"text\":\"\"}"));
  Bezahlstatus s = kasse->bezahlstatus(KZ, nullptr);
  BERICHT("%d Anfrage -> %s, Protokoll: %s", http->anzahlAnfragen, text(s), protokoll->alles);
  TEST_ASSERT_EQUAL_INT(1, http->anzahlAnfragen);
  TEST_ASSERT_TRUE(protokoll->enthaelt("HTTP 500"));
}

void test_C26_post_wird_nie_wiederholt() {
  http->antworte(netzFehler(HttpFehler::TIMEOUT));
  Einfahrt e = kasse->einfahren(KZ, false);
  bool aus = kasse->ausfahren(KZ);
  BERICHT("einfahren -> %s, ausfahren -> %s, %d Anfragen", text(e), aus ? "true" : "false", http->anzahlAnfragen);
  TEST_ASSERT_EQUAL_INT(2, http->anzahlAnfragen);   // je genau 1
  TEST_ASSERT_TRUE(e == Einfahrt::NICHT_ERREICHBAR);
  TEST_ASSERT_FALSE(aus);
}

// ===========================================================================
// Teil 2b: Auswertung Einfahrt / Frei / Ausfahrt
// ===========================================================================
void test_C30_auswertung_einfahrt() {
  const char* g;
  TEST_ASSERT_TRUE(werteEinfahrtAus(httpAntwort(200, "{\"kz\":\"ZH 123456\",\"manuell\":false,\"frei\":2}"), KZ, g) == Einfahrt::OK);
  TEST_ASSERT_TRUE(werteEinfahrtAus(httpAntwort(409, "{\"fehler\":\"bereits_im_parkhaus\",\"text\":\"\"}"), KZ, g) == Einfahrt::BEREITS_IM_PARKHAUS);
  TEST_ASSERT_TRUE(werteEinfahrtAus(httpAntwort(409, "{\"fehler\":\"voll\",\"text\":\"\"}"), KZ, g) == Einfahrt::VOLL);
  TEST_ASSERT_TRUE(werteEinfahrtAus(httpAntwort(409, "Conflict"), KZ, g) == Einfahrt::NICHT_ERREICHBAR);
  TEST_ASSERT_TRUE(werteEinfahrtAus(httpAntwort(500, ""), KZ, g) == Einfahrt::NICHT_ERREICHBAR);
  TEST_ASSERT_TRUE(werteEinfahrtAus(httpAntwort(200, "{\"kz\":\"LU 1\"}"), KZ, g) == Einfahrt::NICHT_ERREICHBAR);
  BERICHT("200->OK, 409 bereits->BEREITS, 409 voll->VOLL, 409 ohne JSON/500/falsches kz->STOERUNG");
}

void test_C31_auswertung_frei() {
  const char* g;
  TEST_ASSERT_EQUAL_INT(2, werteFreiAus(httpAntwort(200, "{\"frei\":2,\"kapazitaet\":3}"), g));
  TEST_ASSERT_EQUAL_INT(0, werteFreiAus(httpAntwort(200, "{\"frei\":0,\"kapazitaet\":3}"), g));
  TEST_ASSERT_EQUAL_INT(-1, werteFreiAus(httpAntwort(200, "{\"frei\":\"2\"}"), g));
  TEST_ASSERT_EQUAL_INT(-1, werteFreiAus(httpAntwort(200, "{\"frei\":-1}"), g));
  TEST_ASSERT_EQUAL_INT(-1, werteFreiAus(httpAntwort(200, "{\"frei\":1.5}"), g));
  TEST_ASSERT_EQUAL_INT(-1, werteFreiAus(httpAntwort(500, ""), g));
  TEST_ASSERT_EQUAL_INT(-1, werteFreiAus(netzFehler(HttpFehler::TIMEOUT), g));
  BERICHT("frei:2->2, frei:0->0, \"2\"/-1/1.5/500/Timeout -> -1 (Stoerung)");
}

void test_C32_auswertung_ausfahrt() {
  const char* g;
  TEST_ASSERT_TRUE(werteAusfahrtAus(httpAntwort(200, "{\"kz\":\"ZH 123456\",\"ausgefahren\":true,\"frei\":3}"), KZ, g));
  TEST_ASSERT_FALSE(werteAusfahrtAus(httpAntwort(409, "{\"fehler\":\"nicht_bezahlt\",\"text\":\"\"}"), KZ, g));
  TEST_ASSERT_FALSE(werteAusfahrtAus(httpAntwort(200, "{\"kz\":\"ZH 123456\",\"ausgefahren\":false}"), KZ, g));
  TEST_ASSERT_FALSE(werteAusfahrtAus(httpAntwort(404, "{\"fehler\":\"unbekannt\",\"text\":\"\"}"), KZ, g));
  BERICHT("200 ausgefahren:true -> true, 409/404/ausgefahren:false -> false");
}

// ===========================================================================
// Teil 3: Verhalten der Schranke mit HttpKasse
// ===========================================================================
void test_C40_ausfahrt_bezahlt_oeffnet() {
  http->antworte(httpAntwort(200, "{\"kz\":\"ZH 123456\",\"bezahlt\":true,\"gebuehr\":200}"));
  http->antworte(httpAntwort(200, "{\"kz\":\"ZH 123456\",\"ausgefahren\":true,\"frei\":3}"));
  Antwort a = aus->kamera("ZH 123456");
  BERICHT("Schranke %s, Meldung: %s", antrieb->istOffen ? "offen" : "zu", aus->meldung());
  TEST_ASSERT_TRUE(a.ok);
  TEST_ASSERT_TRUE(antrieb->istOffen);
  TEST_ASSERT_EQUAL_STRING("/api/v1/ausfahrt", http->anfragen[1].pfad);
}

void test_C41_ausfahrt_nicht_bezahlt_bleibt_zu() {
  http->antworte(httpAntwort(200, "{\"kz\":\"ZH 123456\",\"bezahlt\":false,\"gebuehr\":200}"));
  aus->kamera("ZH 123456");
  BERICHT("Schranke %s, Meldung: %s", antrieb->istOffen ? "offen" : "zu", aus->meldung());
  TEST_ASSERT_FALSE(antrieb->istOffen);
  TEST_ASSERT_EQUAL_STRING(MELDUNG_NICHT_BEZAHLT, aus->meldung());
  TEST_ASSERT_EQUAL_INT(1, http->anzahlAnfragen);   // kein POST /ausfahrt
}

void test_C42_ausfahrt_unbekannt_bleibt_zu() {
  http->antworte(httpAntwort(404, "{\"fehler\":\"unbekannt\",\"text\":\"Fahrzeug nicht im Parkhaus\"}"));
  aus->kamera("ZH 123456");
  BERICHT("Schranke %s, Meldung: %s", antrieb->istOffen ? "offen" : "zu", aus->meldung());
  TEST_ASSERT_FALSE(antrieb->istOffen);
  TEST_ASSERT_EQUAL_STRING(MELDUNG_UNBEKANNT, aus->meldung());
}

void test_C43_ausfahrt_stoerung_bleibt_zu() {
  HttpAntwort stoerungen[] = {
      httpAntwort(500, "{\"fehler\":\"intern\",\"text\":\"\"}"),
      httpAntwort(200, "kein json"),
      httpAntwort(200, "{\"kz\":\"ZH 123456\",\"bezahlt\":\"true\"}"),
      httpAntwort(404, "Nicht gefunden"),
      netzFehler(HttpFehler::TIMEOUT),
      netzFehler(HttpFehler::NICHT_ERREICHBAR),
  };
  for (const HttpAntwort& s : stoerungen) {
    tearDown();
    setUp();
    http->antworte(s);
    aus->kamera("ZH 123456");
    TEST_ASSERT_FALSE(antrieb->istOffen);
    TEST_ASSERT_EQUAL_STRING(MELDUNG_STOERUNG, aus->meldung());
    TEST_ASSERT_TRUE(protokoll->enthaelt("Kasse bezahlt: Stoerung"));
  }
  BERICHT("6 Stoerungen (500, kein JSON, \"true\", 404 text, Timeout, keine Verbindung): Schranke zu, Meldung: %s",
          MELDUNG_STOERUNG);
}

void test_C44_einfahrt_timeout_bleibt_zu_ohne_wiederholung() {
  http->antworte(netzFehler(HttpFehler::TIMEOUT));
  ein->kamera("ZH 123456");
  BERICHT("Schranke %s, %d Anfrage(n), Meldung: %s", antrieb->istOffen ? "offen" : "zu", http->anzahlAnfragen, ein->meldung());
  TEST_ASSERT_FALSE(antrieb->istOffen);
  TEST_ASSERT_EQUAL_INT(1, http->anzahlAnfragen);
  TEST_ASSERT_EQUAL_STRING(MELDUNG_STOERUNG, ein->meldung());
}

void test_C45_einfahrt_voll_und_doppelt() {
  http->antworte(httpAntwort(409, "{\"fehler\":\"voll\",\"text\":\"Parkhaus voll\"}"));
  ein->kamera("ZH 123456");
  TEST_ASSERT_FALSE(antrieb->istOffen);
  TEST_ASSERT_EQUAL_STRING(MELDUNG_BESETZT, ein->meldung());
  tearDown();
  setUp();
  http->antworte(httpAntwort(409, "{\"fehler\":\"bereits_im_parkhaus\",\"text\":\"\"}"));
  ein->kamera("ZH 123456");
  BERICHT("409 voll -> zu, BESETZT; 409 bereits -> zu, Meldung: %s", ein->meldung());
  TEST_ASSERT_FALSE(antrieb->istOffen);
  TEST_ASSERT_NOT_NULL(strstr(ein->meldung(), "bereits im Parkhaus"));
}

void test_C46_display_einfahrt_kasse_nicht_erreichbar() {
  http->antworte(netzFehler(HttpFehler::NICHT_ERREICHBAR));
  const char* m = ein->meldung();
  BERICHT("Display: %s (%d Anfragen)", m, http->anzahlAnfragen);
  TEST_ASSERT_EQUAL_STRING(MELDUNG_STOERUNG, m);
  TEST_ASSERT_EQUAL_INT(2, http->anzahlAnfragen);   // GET /frei mit 1 Wiederholung
}

void test_C47_ausfahrt_austragen_scheitert_oeffnet_trotzdem() {
  http->antworte(httpAntwort(200, "{\"kz\":\"ZH 123456\",\"bezahlt\":true,\"gebuehr\":200}"));
  http->antworte(netzFehler(HttpFehler::TIMEOUT));
  aus->kamera("ZH 123456");
  BERICHT("Schranke %s, Protokoll: %s", antrieb->istOffen ? "offen" : "zu", protokoll->alles);
  TEST_ASSERT_TRUE(antrieb->istOffen);
  TEST_ASSERT_TRUE(protokoll->enthaelt("nicht ausgetragen"));
}

void test_C48_nach_stoerung_neuer_versuch_moeglich() {
  http->antworte(netzFehler(HttpFehler::TIMEOUT));
  http->antworte(netzFehler(HttpFehler::TIMEOUT));
  http->antworte(httpAntwort(200, "{\"kz\":\"ZH 123456\",\"bezahlt\":true,\"gebuehr\":200}"));
  http->antworte(httpAntwort(200, "{\"kz\":\"ZH 123456\",\"ausgefahren\":true,\"frei\":3}"));
  aus->kamera("ZH 123456");
  TEST_ASSERT_FALSE(antrieb->istOffen);
  uhr->vorspulenSek(16);
  aus->tick();                                      // Stoerungsmeldung verschwindet nach 15 s
  TEST_ASSERT_TRUE(Zustand::BEREIT == aus->zustand());
  aus->kamera("ZH 123456");                         // Kasse wieder erreichbar
  BERICHT("1. Versuch zu (Stoerung), nach 15 s bereit, 2. Versuch %s", antrieb->istOffen ? "offen" : "zu");
  TEST_ASSERT_TRUE(antrieb->istOffen);
}

void test_C49_einfahrt_ok_oeffnet() {
  http->antworte(httpAntwort(200, "{\"kz\":\"ZH 123456\",\"manuell\":false,\"frei\":2}"));
  Antwort a = ein->kamera("zh123456");
  BERICHT("Schranke %s, Body: %s, Meldung: %s", antrieb->istOffen ? "offen" : "zu", http->anfragen[0].body, ein->meldung());
  TEST_ASSERT_TRUE(a.ok);
  TEST_ASSERT_TRUE(antrieb->istOffen);
  TEST_ASSERT_EQUAL_STRING("{\"kz\":\"ZH 123456\",\"manuell\":false}", http->anfragen[0].body);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_C01_bezahlt_true);
  RUN_TEST(test_C02_bezahlt_false);
  RUN_TEST(test_C03_404_unbekannt);
  RUN_TEST(test_C04_400_bad_request);
  RUN_TEST(test_C05_404_ohne_json_ist_nicht_unbekannt);
  RUN_TEST(test_C06_500_serverfehler);
  RUN_TEST(test_C07_kein_gueltiges_json);
  RUN_TEST(test_C08_feld_bezahlt_fehlt);
  RUN_TEST(test_C09_bezahlt_als_string);
  RUN_TEST(test_C10_bezahlt_als_zahl_oder_null);
  RUN_TEST(test_C11_antwort_fuer_anderes_kennzeichen);
  RUN_TEST(test_C12_timeout_und_nicht_erreichbar);
  RUN_TEST(test_C13_optionale_felder_und_zusatzfelder);
  RUN_TEST(test_C20_anfrage_bezahlt_url_kodiert);
  RUN_TEST(test_C21_anfrage_einfahrt_json_body);
  RUN_TEST(test_C22_anfrage_ausfahrt_json_body);
  RUN_TEST(test_C23_get_timeout_wird_einmal_wiederholt);
  RUN_TEST(test_C24_get_hoechstens_eine_wiederholung);
  RUN_TEST(test_C25_http_fehler_wird_nicht_wiederholt);
  RUN_TEST(test_C26_post_wird_nie_wiederholt);
  RUN_TEST(test_C30_auswertung_einfahrt);
  RUN_TEST(test_C31_auswertung_frei);
  RUN_TEST(test_C32_auswertung_ausfahrt);
  RUN_TEST(test_C40_ausfahrt_bezahlt_oeffnet);
  RUN_TEST(test_C41_ausfahrt_nicht_bezahlt_bleibt_zu);
  RUN_TEST(test_C42_ausfahrt_unbekannt_bleibt_zu);
  RUN_TEST(test_C43_ausfahrt_stoerung_bleibt_zu);
  RUN_TEST(test_C44_einfahrt_timeout_bleibt_zu_ohne_wiederholung);
  RUN_TEST(test_C45_einfahrt_voll_und_doppelt);
  RUN_TEST(test_C46_display_einfahrt_kasse_nicht_erreichbar);
  RUN_TEST(test_C47_ausfahrt_austragen_scheitert_oeffnet_trotzdem);
  RUN_TEST(test_C48_nach_stoerung_neuer_versuch_moeglich);
  RUN_TEST(test_C49_einfahrt_ok_oeffnet);
  return UNITY_END();
}
