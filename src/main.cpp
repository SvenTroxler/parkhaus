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
Schranke schranken[] = {
  Schranke("ein", true,  antriebEin, kasse, uhr, protokoll),
  Schranke("aus", false, antriebAus, kasse, uhr, protokoll),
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

// POST /api/zahlen?kz=..&art=kreditkarte|twint&ergebnis=ok|fehler  (US3)
void handleZahlen() {
  zeitAusAnfrage();
  uint32_t betrag = 0;
  KassenErgebnis e = kasse.zahlen(server.arg("kz").c_str(), server.arg("art").c_str(),
                                  server.arg("ergebnis") == "ok", &betrag);
  if (e != KassenErgebnis::OK) return sendeFehler(grund(e));
  sendeJson(String("{\"ok\":true,\"betrag\":") + betrag + "}");
}

// POST /api/test/einfahrtszeit?kz=..&minuten=..  (Testmodus, TF-09, TF-20)
void handleTestEinfahrtszeit() {
  zeitAusAnfrage();
  uint32_t minuten = strtoul(server.arg("minuten").c_str(), nullptr, 10);
  KassenErgebnis e = kasse.setzeEinfahrtszeit(server.arg("kz").c_str(), minuten);
  if (e != KassenErgebnis::OK) return sendeFehler(grund(e));
  sendeJson("{\"ok\":true}");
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
  WiFi.mode(WIFI_AP);
  WiFi.softAP(WLAN_SSID, WLAN_PASSWORT);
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
  server.on("/api/zahlen", handleZahlen);
  server.on("/api/test/einfahrtszeit", handleTestEinfahrtszeit);
  server.onNotFound([]() { server.send(404, "text/plain", "Nicht gefunden"); });
}

void setup() {
  Serial.begin(SERIAL_BAUDRATE);
  starteSchranken();
  starteWlan();
  registriereRouten();
  server.begin();
  Serial.printf("Parkhaus bereit: WLAN \"%s\", http://%s\n", WLAN_SSID, WiFi.softAPIP().toString().c_str());
}

void loop() {
  server.handleClient();
  for (auto& s : schranken) s.tick();
}
