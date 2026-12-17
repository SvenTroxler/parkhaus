#pragma once
// Server-Seite der Kassen-Schnittstelle (HTTP, Spezifikation: docs/schnittstelle-kasse.md).
//
// KassenApi kennt kein WLAN und keinen Webserver: Sie bekommt eine Anfrage
// (IAnfrage) und liefert Statuscode + JSON (ApiAntwort). Dadurch verwenden der
// Pico (WebServer, src/main.cpp) und der Kassen-Simulator auf dem PC
// (tools/kassen-simulator) genau denselben Code.

#include <stdint.h>
#include "kasse.h"

// Eine HTTP-Anfrage, wie sie beim Server ankommt.
class IAnfrage {
 public:
  virtual ~IAnfrage() {}
  virtual const char* methode() = 0;                     // "GET", "POST", ...
  virtual const char* pfad() = 0;                        // ohne Query, z.B. "/api/v1/bezahlt"
  virtual bool hatParameter(const char* name) = 0;       // Query-Parameter vorhanden?
  virtual const char* parameter(const char* name) = 0;   // URL-dekodiert, "" wenn er fehlt
  virtual const char* contentType() = 0;                 // Header Content-Type, "" wenn er fehlt
  virtual const char* body() = 0;                        // Request-Body, "" wenn leer
};

struct ApiAntwort {
  int status = 200;
  const char* contentType = "application/json";
  const char* allow = nullptr;                           // Header "Allow" bei 405
  char body[256] = {0};
};

// Pfade (Version 1 der Schnittstelle)
#define API_PFAD_BEZAHLT   "/api/v1/bezahlt"
#define API_PFAD_FREI      "/api/v1/frei"
#define API_PFAD_EINFAHRT  "/api/v1/einfahrt"
#define API_PFAD_AUSFAHRT  "/api/v1/ausfahrt"
#define API_PFAD_RESET     "/api/v1/test/reset"
// Weboberflaeche der Kasse (bestehend, nicht Teil der Schranken-Schnittstelle)
#define API_PFAD_ZAHLEN    "/api/zahlen"
#define API_PFAD_TEST_ZEIT "/api/test/einfahrtszeit"

static const unsigned API_MAX_BODY = 512;                // groessere Bodies -> 413

class KassenApi {
 public:
  // testmodus: Test-Endpunkte (Zuruecksetzen, Einfahrtszeit) sind aktiv
  KassenApi(Kasse& kasse, bool testmodus) : kasse_(kasse), testmodus_(testmodus) {}

  // Ist die API fuer diesen Pfad zustaendig? (sonst: HTML-Seiten / 404 des Webservers)
  static bool zustaendig(const char* pfad);

  ApiAntwort bearbeite(IAnfrage& anfrage);

 private:
  ApiAntwort bezahlt(IAnfrage& a);
  ApiAntwort frei(IAnfrage& a);
  ApiAntwort einfahrt(IAnfrage& a);
  ApiAntwort ausfahrt(IAnfrage& a);
  ApiAntwort reset(IAnfrage& a);
  ApiAntwort zahlen(IAnfrage& a);
  ApiAntwort testEinfahrtszeit(IAnfrage& a);

  Kasse& kasse_;
  bool testmodus_;
};
