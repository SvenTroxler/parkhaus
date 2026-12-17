// Parksystem - ein Raspberry Pi Pico W
// Steuert Ein- und Ausfahrtsschranke (Servos), simuliert die Kameras ueber eine
// Weboberflaeche, fuehrt die Fahrzeugliste, berechnet die Parkgebuehr und nimmt
// (simulierte) Zahlungen entgegen.
// Sven Troxler & Lukas Traut
//
// Diese Datei verbindet nur noch Hardware und Weboberflaeche mit der Logik
// (lib/parksystem). Die Logik selbst ruft keine Hardware-Funktionen auf.

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>

#include "config.h"
#include "hardware.h"
#include "kasse.h"
#include "kassen_api.h"
#include "http_kasse.h"
#include "schranke.h"
#include "webseite.h"

// ---------------------------------------------------------------------------
// Abhaengigkeiten erzeugen und der Logik uebergeben (Dependency Injection)
// ---------------------------------------------------------------------------
WebServer server(80);

PicoUhr uhr;
SerialProtokoll protokoll;
ServoAntrieb antriebEin(PIN_SERVO_EIN);
ServoAntrieb antriebAus(PIN_SERVO_AUS);

Kasse kasse(uhr, protokoll);
KassenApi kassenApi(kasse, TESTMODUS);   // HTTP-Schnittstelle der Kasse (docs/schnittstelle-kasse.md)

#ifdef KASSE_URL
// Variante "zwei Picos": Dieser Pico ist der Schranken-Pico und fragt die Kasse
// auf dem anderen Pico ueber HTTP (build_flags = -DKASSE_URL=\"http://192.168.42.1\")
PicoHttpClient kassenHttp(KASSE_URL, KASSE_TIMEOUT_MS);
HttpKasse kasseFuerSchranken(kassenHttp, protokoll);
#else
// Standard: Kasse und Schranken auf demselben Pico (direkter Aufruf)
Kasse& kasseFuerSchranken = kasse;
#endif

Schranke schranken[] = {
  Schranke("ein", true,  antriebEin, kasseFuerSchranken, uhr, protokoll),
  Schranke("aus", false, antriebAus, kasseFuerSchranken, uhr, protokoll),
};
Schranke& schrankeEin = schranken[0];
Schranke& schrankeAus = schranken[1];

// ---------------------------------------------------------------------------
// Hilfsfunktionen Web
// ---------------------------------------------------------------------------
void zeitAusAnfrage() {
  if (server.hasArg("t")) uhr.setzeUnixZeit(strtoul(server.arg("t").c_str(), nullptr, 10));
}

void sendeJson(const String& json) {
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", json);
}

// Text als JSON-String in Anfuehrungszeichen (" im Text wird zu ')
String jsonText(const char* text) {
  String escaped = text;
  escaped.replace("\"", "'");
  return "\"" + escaped + "\"";
}

const char* jsonBool(bool wert) { return wert ? "true" : "false"; }

void antworte(const Antwort& a) {
  sendeJson(String("{\"ok\":") + jsonBool(a.ok) + ",\"text\":" + jsonText(a.text) + "}");
}

void sendeFehler(const char* grund) {
  sendeJson(String("{\"ok\":false,\"grund\":") + jsonText(grund) + "}");
}

Schranke* schrankeAusAnfrage() {
  String id = server.arg("seite");
  for (auto& s : schranken) if (id == s.id()) return &s;
  return nullptr;
}

String schrankeJson(Schranke& s) {
  String json = "{\"zustand\":";
  json += jsonText(zustandText(s.zustand()));
  json += ",\"meldung\":";  json += jsonText(s.meldung());
  json += ",\"typ\":";      json += jsonText(s.typ());
  json += ",\"kz\":";       json += jsonText(s.kz());
  json += ",\"offen\":";    json += jsonBool(s.zustand() == Zustand::OFFEN);
  json += ",\"hilfe\":";    json += jsonBool(s.zustand() == Zustand::HILFE);
  json += "}";
  return json;
}

// Schranken-Aktion ausfuehren: Seite suchen, Aktion aufrufen, Antwort senden
template <typename F>
void schrankenAktion(F aktion) {
  zeitAusAnfrage();
  Schranke* s = schrankeAusAnfrage();
  if (!s) return antworte({false, "Seite fehlt"});
  antworte(aktion(*s));
}

// ---------------------------------------------------------------------------
// Web-Schnittstelle Schranken
// ---------------------------------------------------------------------------
// GET /api/status
void handleStatus() {
  zeitAusAnfrage();
  String json = "{\"frei\":";
  json += kasse.freiePlaetze();
  json += ",\"kapazitaet\":";  json += KAPAZITAET;
  json += ",\"ein\":";         json += schrankeJson(schrankeEin);
  json += ",\"aus\":";         json += schrankeJson(schrankeAus);
  json += "}";
  sendeJson(json);
}

// ---------------------------------------------------------------------------
// Web-Schnittstelle Kasse
// ---------------------------------------------------------------------------
// GET /api/fahrzeuge
void handleFahrzeuge() {
  zeitAusAnfrage();
  String json = "{\"jetzt\":";
  json += kasse.jetzt();
  json += ",\"kapazitaet\":";   json += KAPAZITAET;
  json += ",\"frei\":";         json += kasse.freiePlaetze();
  json += ",\"fahrzeuge\":[";
  bool erstes = true;
  for (int i = 0; i < KAPAZITAET; i++) {
    const Fahrzeug& f = kasse.platz(i);
    if (f.kz[0] == '\0') continue;
    if (!erstes) json += ",";
    json += "{\"kz\":";        json += jsonText(f.kz);
    json += ",\"ein\":";       json += f.einfahrt;
    json += ",\"manuell\":";   json += jsonBool(f.manuell);
    json += ",\"bezahlt\":";   json += jsonBool(f.bezahlt);
    json += ",\"gebuehr\":";     json += kasse.gebuehr(f);
    json += "}";
    erstes = false;
  }
  json += "]}";
  sendeJson(json);
}

// Alle Anfragen an /api/v1/*, /api/zahlen und /api/test/* beantwortet die KassenApi
// (lib/parksystem). Hier wird nur die Anfrage des WebServers uebersetzt.
class WebServerAnfrage : public IAnfrage {
 public:
  WebServerAnfrage()
      : pfad_(server.uri()), body_(server.hasArg("plain") ? server.arg("plain") : String()),
        contentType_(server.header("Content-Type")) {}

  const char* methode() override {
    switch (server.method()) {
      case HTTP_GET:    return "GET";
      case HTTP_POST:   return "POST";
      case HTTP_PUT:    return "PUT";
      case HTTP_DELETE: return "DELETE";
      case HTTP_PATCH:  return "PATCH";
      default:          return "ANDERE";
    }
  }
  const char* pfad() override { return pfad_.c_str(); }
  bool hatParameter(const char* name) override { return server.hasArg(name); }
  const char* parameter(const char* name) override {
    wert_ = server.arg(name);
    return wert_.c_str();
  }
  const char* contentType() override { return contentType_.c_str(); }
  const char* body() override { return body_.c_str(); }

 private:
  String pfad_, body_, contentType_, wert_;
};

void handleApiOderNichtGefunden() {
  if (!KassenApi::zustaendig(server.uri().c_str())) {
    server.send(404, "text/plain", "Nicht gefunden");
    return;
  }
  zeitAusAnfrage();
  WebServerAnfrage anfrage;
  ApiAntwort antwort = kassenApi.bearbeite(anfrage);
  server.sendHeader("Cache-Control", "no-store");
  if (antwort.allow) server.sendHeader("Allow", antwort.allow);
  server.send(antwort.status, antwort.contentType, antwort.body);
}

// ---------------------------------------------------------------------------
// Setup / Loop
// ---------------------------------------------------------------------------
void starteSchranken() {
  antriebEin.begin();
  antriebAus.begin();
  for (auto& s : schranken) s.start();   // Schranke zu
}

// Der Pico spannt selbst das WLAN auf (Access Point)
void starteWlan() {
#ifdef KASSE_URL
  WiFi.mode(WIFI_STA);                      // Schranken-Pico: ins WLAN des Kassen-Picos
  WiFi.begin(WLAN_SSID, WLAN_PASSWORT);
#else
  WiFi.mode(WIFI_AP);
  WiFi.softAP(WLAN_SSID, WLAN_PASSWORT);
#endif
}

void registriereRouten() {
  server.on("/", HTTP_GET, []() { server.send(200, "text/html; charset=utf-8", SCHRANKEN_SEITE); });
  server.on("/kasse", HTTP_GET, []() { server.send(200, "text/html; charset=utf-8", KASSE_SEITE); });
  server.on("/api/status", handleStatus);
  // POST /api/kamera?seite=ein|aus&kz=..   (Kamera-Simulation, leer = nicht erkannt)
  server.on("/api/kamera", []() { schrankenAktion([](Schranke& s) { return s.kamera(server.arg("kz").c_str()); }); });
  // POST /api/hilfe?seite=..   (AK 6.2: Hilfe-Taste benachrichtigt das Personal)
  server.on("/api/hilfe", []() { schrankenAktion([](Schranke& s) { return s.hilfe(); }); });
  // POST /api/manuell?seite=..&kz=..   (Personal erfasst Kennzeichen, AK 6.2-6.4)
  server.on("/api/manuell", []() { schrankenAktion([](Schranke& s) { return s.manuell(server.arg("kz").c_str()); }); });
  // POST /api/hilfe_beenden?seite=..
  server.on("/api/hilfe_beenden", []() { schrankenAktion([](Schranke& s) { return s.hilfeBeenden(); }); });
  // POST /api/durchfahrt?seite=..   (AK 2.3: Schranke schliesst nach der Durchfahrt)
  server.on("/api/durchfahrt", []() { schrankenAktion([](Schranke& s) { return s.durchfahrt(); }); });
  server.on("/api/fahrzeuge", handleFahrzeuge);
  // Kassen-API (/api/v1/*, /api/zahlen, /api/test/*): eine Stelle fuer alle Methoden,
  // damit falsche Methoden und unbekannte URLs einheitlich als JSON beantwortet werden
  server.collectHeaders("Content-Type");
  server.onNotFound(handleApiOderNichtGefunden);
}

void setup() {
  Serial.begin(SERIAL_BAUDRATE);
  starteSchranken();
  starteWlan();
  registriereRouten();
  server.begin();
  Serial.printf("Parkhaus bereit: WLAN \"%s\", http://%s\n", WLAN_SSID, (WiFi.getMode() == WIFI_AP ? WiFi.softAPIP() : WiFi.localIP()).toString().c_str());
}

void loop() {
  server.handleClient();
  for (auto& s : schranken) s.tick();
}
