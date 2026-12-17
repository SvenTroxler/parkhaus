// Kassen-Simulator: die Kasse des Parksystems als HTTP-Server auf dem PC.
//
// Verwendet dieselbe Logik wie der Pico (lib/parksystem: Kasse, KassenApi).
// Nur der HTTP-Server (hier: ein kleiner Socket-Server statt WebServer des
// Pico) und die Uhr (Systemzeit statt Browserzeit) sind anders.
// Damit lassen sich die Schnittstellentests (tests/schnittstelle) ohne Pico
// und ohne WLAN ausfuehren.
//
// Bauen:   tools/kassen-simulator/bauen.ps1   (oder bauen.sh)
// Starten: kassen_simulator [port]            (Standard: 8080, Testmodus aktiv)

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <chrono>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET Socket;
#define schliesseSocket closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int Socket;
#define INVALID_SOCKET (-1)
#define schliesseSocket close
#endif

#include "kasse.h"
#include "kassen_api.h"

// ---------------------------------------------------------------------------
// Abhaengigkeiten der Kasse
// ---------------------------------------------------------------------------
class SystemUhr : public IUhr {
 public:
  uint32_t unixZeit() override { return (uint32_t)time(nullptr); }
  uint32_t laufzeitMs() override {
    using namespace std::chrono;
    return (uint32_t)duration_cast<milliseconds>(steady_clock::now() - start_).count();
  }

 private:
  std::chrono::steady_clock::time_point start_ = std::chrono::steady_clock::now();
};

class KonsolenProtokoll : public IProtokoll {
 public:
  void schreibe(const char* text) override { printf("  [kasse] %s\n", text); }
};

// ---------------------------------------------------------------------------
// HTTP-Anfrage
// ---------------------------------------------------------------------------
static std::string urlDekodieren(const std::string& s) {
  std::string out;
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] == '+') {
      out += ' ';
    } else if (s[i] == '%' && i + 2 < s.size() && isxdigit((unsigned char)s[i + 1]) &&
               isxdigit((unsigned char)s[i + 2])) {
      out += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16);
      i += 2;
    } else {
      out += s[i];
    }
  }
  return out;
}

class SocketAnfrage : public IAnfrage {
 public:
  std::string methode_, pfad_, contentType_, body_;
  std::map<std::string, std::string> parameter_;

  void leseQuery(const std::string& query) {
    size_t pos = 0;
    while (pos <= query.size() && !query.empty()) {
      size_t ende = query.find('&', pos);
      if (ende == std::string::npos) ende = query.size();
      std::string paar = query.substr(pos, ende - pos);
      size_t gleich = paar.find('=');
      std::string name = urlDekodieren(paar.substr(0, gleich));
      std::string wert = gleich == std::string::npos ? "" : urlDekodieren(paar.substr(gleich + 1));
      if (!name.empty()) parameter_[name] = wert;
      pos = ende + 1;
    }
  }

  const char* methode() override { return methode_.c_str(); }
  const char* pfad() override { return pfad_.c_str(); }
  bool hatParameter(const char* name) override { return parameter_.count(name) > 0; }
  const char* parameter(const char* name) override {
    auto it = parameter_.find(name);
    return it == parameter_.end() ? "" : it->second.c_str();
  }
  const char* contentType() override { return contentType_.c_str(); }
  const char* body() override { return body_.c_str(); }
};

static const char* statusText(int status) {
  switch (status) {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 413: return "Payload Too Large";
    case 415: return "Unsupported Media Type";
    case 500: return "Internal Server Error";
    default:  return "";
  }
}

static void sende(Socket s, int status, const char* contentType, const std::string& body, const char* allow) {
  char kopf[512];
  snprintf(kopf, sizeof(kopf),
           "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %u\r\nCache-Control: no-store\r\n"
           "%s%s%sConnection: close\r\n\r\n",
           status, statusText(status), contentType, (unsigned)body.size(), allow ? "Allow: " : "",
           allow ? allow : "", allow ? "\r\n" : "");
  std::string antwort = std::string(kopf) + body;
  send(s, antwort.data(), (int)antwort.size(), 0);
}

static std::string kleinschreiben(std::string s) {
  for (auto& c : s) c = (char)tolower((unsigned char)c);
  return s;
}

// Liest eine Anfrage. false = keine gueltige HTTP-Anfrage
static bool leseAnfrage(Socket s, SocketAnfrage& a) {
  std::string daten;
  char puffer[2048];
  size_t kopfEnde;
  while ((kopfEnde = daten.find("\r\n\r\n")) == std::string::npos) {
    int n = recv(s, puffer, sizeof(puffer), 0);
    if (n <= 0 || daten.size() > 16384) return false;
    daten.append(puffer, n);
  }
  std::string kopf = daten.substr(0, kopfEnde);
  std::string rest = daten.substr(kopfEnde + 4);

  size_t zeilenEnde = kopf.find("\r\n");
  std::string ersteZeile = kopf.substr(0, zeilenEnde);
  size_t l1 = ersteZeile.find(' '), l2 = ersteZeile.rfind(' ');
  if (l1 == std::string::npos || l2 == l1) return false;
  a.methode_ = ersteZeile.substr(0, l1);
  std::string ziel = ersteZeile.substr(l1 + 1, l2 - l1 - 1);
  size_t frage = ziel.find('?');
  a.pfad_ = ziel.substr(0, frage);
  if (frage != std::string::npos) a.leseQuery(ziel.substr(frage + 1));

  size_t laenge = 0;
  size_t pos = zeilenEnde == std::string::npos ? kopf.size() : zeilenEnde + 2;
  while (pos < kopf.size()) {
    size_t ende = kopf.find("\r\n", pos);
    if (ende == std::string::npos) ende = kopf.size();
    std::string zeile = kopf.substr(pos, ende - pos);
    size_t dp = zeile.find(':');
    if (dp != std::string::npos) {
      std::string name = kleinschreiben(zeile.substr(0, dp));
      std::string wert = zeile.substr(dp + 1);
      while (!wert.empty() && wert[0] == ' ') wert.erase(0, 1);
      if (name == "content-length") laenge = strtoul(wert.c_str(), nullptr, 10);
      if (name == "content-type") a.contentType_ = wert;
    }
    pos = ende + 2;
  }
  if (laenge > 65536) laenge = 65536;
  while (rest.size() < laenge) {
    int n = recv(s, puffer, sizeof(puffer), 0);
    if (n <= 0) break;
    rest.append(puffer, n);
  }
  a.body_ = rest.substr(0, laenge);
  return true;
}

void bearbeite(Socket client, KassenApi& api, std::mutex& kassenSperre);

int main(int argc, char** argv) {
  int port = argc > 1 ? atoi(argv[1]) : 8080;
  setvbuf(stdout, nullptr, _IONBF, 0);

#ifdef _WIN32
  WSADATA wsa;
  WSAStartup(MAKEWORD(2, 2), &wsa);
#endif

  SystemUhr uhr;
  KonsolenProtokoll protokoll;
  Kasse kasse(uhr, protokoll);
  KassenApi api(kasse, true);   // Testmodus aktiv

  Socket server = socket(AF_INET, SOCK_STREAM, 0);
  int ja = 1;
  setsockopt(server, SOL_SOCKET, SO_REUSEADDR, (const char*)&ja, sizeof(ja));
  sockaddr_in adresse{};
  adresse.sin_family = AF_INET;
  adresse.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  adresse.sin_port = htons((uint16_t)port);
  if (bind(server, (sockaddr*)&adresse, sizeof(adresse)) != 0 || listen(server, 16) != 0) {
    fprintf(stderr, "Port %d nicht verfuegbar\n", port);
    return 1;
  }
  printf("Kassen-Simulator bereit: http://127.0.0.1:%d (Kapazitaet %d, Testmodus)\n", port, KAPAZITAET);

  // Jede Verbindung in einem eigenen Thread, damit eine offene, aber leere
  // Verbindung die anderen nicht blockiert (der WebServer des Pico verwirft sie
  // nach 30 ms, sobald ein anderer Client wartet, sonst nach 5 s).
  // Die Kasse selbst bearbeitet - wie auf dem Pico - eine Anfrage nach der anderen.
  std::mutex kassenSperre;
  while (true) {
    Socket client = accept(server, nullptr, nullptr);
    if (client == INVALID_SOCKET) continue;
    std::thread([client, &api, &kassenSperre]() { bearbeite(client, api, kassenSperre); }).detach();
  }
}

void bearbeite(Socket client, KassenApi& api, std::mutex& kassenSperre) {
#ifdef _WIN32
    DWORD warten = 5000;   // HTTP_MAX_DATA_WAIT des Pico-WebServers
#else
    timeval warten{5, 0};
#endif
    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, (const char*)&warten, sizeof(warten));
    SocketAnfrage anfrage;
    if (!leseAnfrage(client, anfrage)) {
      sende(client, 400, "text/plain", "Ungueltige Anfrage", nullptr);
    } else if (!KassenApi::zustaendig(anfrage.pfad_.c_str())) {
      sende(client, 404, "text/plain", "Nicht gefunden", nullptr);   // wie onNotFound des Pico
      printf("%s %s -> 404 (keine API)\n", anfrage.methode_.c_str(), anfrage.pfad_.c_str());
    } else {
      std::lock_guard<std::mutex> sperre(kassenSperre);
      ApiAntwort antwort = api.bearbeite(anfrage);
      sende(client, antwort.status, antwort.contentType, antwort.body, antwort.allow);
      printf("%s %s -> %d %s\n", anfrage.methode_.c_str(), anfrage.pfad_.c_str(), antwort.status, antwort.body);
    }
#ifdef _WIN32
    shutdown(client, SD_SEND);
#else
    shutdown(client, SHUT_WR);
#endif
    schliesseSocket(client);
}
