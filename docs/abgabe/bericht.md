<div class="titel" markdown="1">

# Schnittstellen testen – Parksystem

**A07-01 · Schnittstelle Schranke ↔ Kasse**

| | |
|---|---|
| **Gruppe** | Sven Troxler, Lukas Traut |
| **Datum** | {{DATUM}} |
| **Repository** | `github.com/SvenTroxler/parkhaus`, Branch `schnittstellen` (Basis: Branch `refactoring`, Commit `e62e749`) |
| **Grundlagen** | A01-01-02 Anforderungen, A01-03 Umsetzung, A02-01 Test Doubles, Code-Review/Refactoring |

### Mitwirkung

| Teil | Sven Troxler | Lukas Traut |
|---|---|---|
| Spezifikation der Schnittstelle (Kap. 2) | Endpunkte, Fehlercodes, Kennzeichenregeln | Verhalten der Schranke (Kap. 2.7), Review |
| Server-Seite (Kap. 3, 5) | Kassen-API, Kassen-Simulator, pytest-Tests | Review der Testfälle |
| Client-Seite (Kap. 4, 5) | Review der Testfälle | HttpKasse, Test Doubles, Unity-Tests |
| Testdurchführung und Protokoll (Kap. 6) | Server-Seite | Client-Seite |
| Abweichungen und Fazit (Kap. 7, 8) | gemeinsam | gemeinsam |

</div>

<div class="inhalt" markdown="1">

**Inhalt**

| | | |
|---|---|--:|
| 1 | Ausgangslage | {{SEITE:1 Ausgangslage}} |
| 2 | Spezifikation der Schnittstelle Schranke ↔ Kasse | {{SEITE:2 Spezifikation der Schnittstelle Schranke ↔ Kasse}} |
| 3 | Testfälle Server-Seite (Kasse) | {{SEITE:3 Testfälle Server-Seite (Kasse)}} |
| 4 | Testfälle Client-Seite (Schranke) | {{SEITE:4 Testfälle Client-Seite (Schranke)}} |
| 5 | Werkzeuge, Ausführung und Auszüge aus dem Testcode | {{SEITE:5 Werkzeuge, Ausführung und Auszüge aus dem Testcode}} |
| 6 | Testprotokoll | {{SEITE:6 Testprotokoll}} |
| 7 | Gefundene Fehler und Abweichungen | {{SEITE:7 Gefundene Fehler und Abweichungen}} |
| 8 | Fazit | {{SEITE:8 Fazit}} |
| 9 | Abgleich mit dem Auftrag | {{SEITE:9 Abgleich mit dem Auftrag}} |

</div>

## 1 Ausgangslage

Unser Parksystem lief bisher auf **einem** Pico W: Die Schranken riefen die Kasse direkt als C++-Objekt auf (Schnittstelle `IKasse` aus der Aufgabe Test Doubles). Eine HTTP-Schnittstelle zwischen Schranke und Kasse gab es nicht, der Testfall TF-16 („Kasse nicht erreichbar“) war deshalb als „entfällt“ markiert. Getestet war die Schnittstelle nur indirekt über die Weboberfläche.

Für diese Aufgabe haben wir `IKasse` als echte HTTP-Schnittstelle umgesetzt, so dass Kasse und Schranken auf **zwei Picos** laufen können:

| Teil | Datei | Aufgabe |
|---|---|---|
| Server (Kasse) | `lib/parksystem/src/kassen_api.*` | Beantwortet die Anfragen nach Spezifikation. Kennt keinen Webserver, sondern nur Anfrage → Statuscode + JSON. |
| | `src/main.cpp` | Verbindet die Kassen-API mit dem WebServer des Pico. |
| | `tools/kassen-simulator/` | Dieselbe Kassen-API auf dem PC (kleiner Socket-Server) – zum Testen ohne Pico. |
| Client (Schranke) | `lib/parksystem/src/http_kasse.*` | `HttpKasse` implementiert `IKasse` über HTTP. Das **Auswerten** der Antwort ist vom HTTP-Aufruf getrennt (reine Funktionen `werte…Aus()`). |
| | `src/hardware.h` | `PicoHttpClient`: der eigentliche HTTP-Aufruf (HTTPClient des Pico). |
| Gemeinsam | `lib/parksystem/src/json.*` | Kleiner JSON-Leser für flache Objekte (Server und Client). |

Standard bleibt die Variante mit einem Pico (`pio run -e pico`). Die Variante „zwei Picos“ wird mit `pio run -e pico_schranke` gebaut (Schranken-Pico mit `KASSE_URL`).

```
 Schranken-Pico                                   Kassen-Pico
 ┌───────────────────────┐     HTTP / WLAN      ┌────────────────────────┐
 │ Schranke ─▶ HttpKasse │ ── GET /api/v1/… ──▶ │ WebServer ─▶ KassenApi │
 │   (IKasse)   │        │ ◀── JSON + Status ── │              │         │
 │     PicoHttpClient    │                      │            Kasse       │
 └───────────────────────┘                      └────────────────────────┘
 Test: StubHttpClient (Unity)                    Test: pytest + requests
                                                 gegen Simulator oder Pico
```

{{SPEZIFIKATION}}

## 3 Testfälle Server-Seite (Kasse)

Die Kasse wird als **Black Box** nur über HTTP getestet (pytest + requests). Vor **jedem** Testfall wird sie mit `POST /api/v1/test/reset` in einen bekannten Zustand gebracht (leeres Parkhaus, 3 Plätze). Testdaten werden ebenfalls nur über die Schnittstelle hergestellt (`POST /api/v1/einfahrt`, `POST /api/zahlen`). Dadurch sind die Tests wiederholbar und unabhängig von der Reihenfolge.

Parametrisierte Testfälle prüfen mehrere Eingaben; die Anzahl steht in der Spalte „Var.“.

{{SERVER_TESTFAELLE}}

## 4 Testfälle Client-Seite (Schranke)

Die Antworten der Kasse werden mit dem Test Double **`StubHttpClient`** vorgegeben – auch solche, die die echte Kasse nie senden würde (500, kaputtes JSON, `"true"` als String, Timeout). Der Stub zeichnet zusätzlich jede Anfrage auf (Mock), damit Methode, URL, Body und Anzahl Wiederholungen geprüft werden können. `MerkProtokoll` (Spy) prüft, dass Störungen protokolliert werden. Die Tests erweitern die automatisierten Tests aus A02-01 (`pio test -e native`) und laufen ohne WLAN.

| Test Double | Ersetzt | Art | Zweck |
|---|---|---|---|
| `StubHttpClient` | `IHttpClient` (WLAN/HTTP) | Stub + Mock | Antworten der Kasse vorgeben, Anfragen aufzeichnen |
| `MerkProtokoll` | `IProtokoll` | Spy | prüfen, was protokolliert wurde |
| `MockAntrieb` | `ISchrankenAntrieb` (Servo) | Mock (aus A02-01) | Schranke offen / zu? |
| `FakeUhr` | `IUhr` | Fake (aus A02-01) | 15 s Anzeigedauer ohne Warten |

{{CLIENT_TESTFAELLE}}

## 5 Werkzeuge, Ausführung und Auszüge aus dem Testcode

### 5.1 Gewählte Werkzeuge

| Seite | Werkzeug | Begründung |
|---|---|---|
| Server | **Python, pytest, requests** | Testfälle als Code (versioniert, wiederholbar), Parametrisierung für Grenzwerte, Threads für Robustheitstests, Statuscodes/Header/Datentypen einfach prüfbar. |
| Server | **Kassen-Simulator** (C++) | Läuft mit **derselben** Kassen-Logik und Kassen-API wie der Pico; Tests auch ohne Hardware. Mit `KASSE_URL` laufen dieselben Tests gegen den echten Pico. |
| Client | **PlatformIO native + Unity** | Bestehende Testumgebung aus A02-01, erweitert um `test_http_kasse`. |

### 5.2 Anleitung

```powershell
# einmalig
python -m pip install pytest requests

# Server-Seite gegen den Simulator (wird automatisch gebaut und gestartet)
python -m pytest tests/schnittstelle -v

# Server-Seite gegen den echten Kassen-Pico (Laptop im WLAN Parkhaus-Troxler-Traut)
$env:KASSE_URL = "http://192.168.42.1"; python -m pytest tests/schnittstelle -v

# Client-Seite (und alle bisherigen Tests aus A02-01)
pio test -e native -v

# Firmware: ein Pico (Standard) bzw. Schranken-Pico für die Variante mit zwei Picos
pio run -e pico
pio run -e pico_schranke
```

Der Simulator lässt sich auch von Hand starten (`tools/kassen-simulator/bauen.ps1`, dann `kassen_simulator.exe 8080`) und z.B. mit curl ansprechen:

```powershell
curl.exe -i -X POST http://127.0.0.1:8080/api/v1/einfahrt -H "Content-Type: application/json" -d '{\"kz\":\"ZH 123456\"}'
curl.exe -i "http://127.0.0.1:8080/api/v1/bezahlt?kz=ZH%20123456"
```

### 5.3 Auszüge Server-Seite (`tests/schnittstelle/`)

Bekannter Ausgangszustand vor jedem Testfall (`conftest.py`):

{{CODE:tests/schnittstelle/conftest.py:@pytest.fixture\ndef api:py}}

Negativtest mit acht ungültigen JSON-Bodies:

{{CODE:tests/schnittstelle/test_kasse_api.py:@pytest.mark.parametrize("body", [:py}}

Formattest – `true` statt `"true"`:

{{CODE:tests/schnittstelle/test_kasse_api.py:def test_S41_:py}}

Robustheit – Abfragen während einer Bezahlung:

{{CODE:tests/schnittstelle/test_kasse_api.py:def test_S52_:py}}

### 5.4 Auszüge Client-Seite (`test/`, `lib/parksystem/src/`)

Test Double für den HTTP-Client (`test/doubles/doubles.h`, gekürzt):

{{CODE:test/doubles/doubles.h:class StubHttpClient:cpp}}

Auswertung der Antwort, getrennt vom HTTP-Aufruf (`http_kasse.cpp`):

{{CODE:lib/parksystem/src/http_kasse.cpp:Bezahlstatus werteBezahltAus:cpp}}

`"true"` als String darf die Schranke nicht öffnen:

{{CODE:test/test_http_kasse/test_http_kasse.cpp:void test_C09_:cpp}}

Wiederholungsregel – höchstens eine Wiederholung, Störung wird protokolliert:

{{CODE:test/test_http_kasse/test_http_kasse.cpp:void test_C24_:cpp}}

Sechs Arten von Störungen – die Schranke bleibt immer zu:

{{CODE:test/test_http_kasse/test_http_kasse.cpp:void test_C43_:cpp}}

## 6 Testprotokoll

{{PROTOKOLL}}

### 6.5 Test mit zwei echten Picos (vorbereitet, noch nicht durchgeführt)

Der Testlauf in 6.1 bis 6.4 lief ohne Hardware. Für den Betrieb mit zwei Picos über WLAN haben wir die folgenden Testfälle vorbereitet. Sie werden nachgeholt, sobald zwei Pico W mit Servos gleichzeitig zur Verfügung stehen. Aufbau: Kassen-Pico mit `pio run -e pico -t upload`, Schranken-Pico mit `pio run -e pico_schranke -t upload`, Laptop im WLAN `Parkhaus-Troxler-Traut`.

| ID | Testfall | Bezug | Erwartet | Tatsächlich | Status |
|---|---|---|---|---|:-:|
| H-01 | Server-Tests gegen den Kassen-Pico (`KASSE_URL=http://192.168.42.1`) | Kap. 3 | alle 74 Ausführungen OK, Antwortzeit < 1 s | – | offen |
| H-02 | Schranken-Pico startet und verbindet sich mit dem WLAN des Kassen-Picos | 2.1 | Einfahrt zeigt „Willkommen – bitte vorfahren“ | – | offen |
| H-03 | Einfahrt `ZH 123456` an der Schranke | 2.5.3 | Schranke öffnet, Fahrzeug erscheint in der Kasse (`/kasse`) | – | offen |
| H-04 | Ausfahrt ohne Bezahlung, danach bezahlen und erneut ausfahren | 2.5.1, 2.5.4 | zuerst zu mit „Bitte zuerst an der Kasse bezahlen“, nach der Zahlung offen, Fahrzeug ausgetragen | – | offen |
| H-05 | Kassen-Pico ausschalten, dann Ausfahrt (TF-16) | 2.7 | Schranke bleibt zu, „Störung – Kasse nicht erreichbar“ nach höchstens 4 s | – | offen |
| H-06 | Kassen-Pico wieder einschalten, Ausfahrt nach 15 s erneut | 2.7 | Schranke öffnet wieder normal | – | offen |

## 7 Gefundene Fehler und Abweichungen

Gefunden haben wir die Punkte beim **Spezifizieren** (S) und beim **Testen** (T). „Vorher“ bezeichnet den Stand vor dieser Aufgabe (Branch `refactoring`).

| Nr. | Gefunden | Fehler / Abweichung | Umgang | Test |
|---|:-:|---|---|---|
| A-1 | S | **Es gab keine HTTP-Schnittstelle** zwischen Schranke und Kasse (ein Pico, direkter Aufruf). TF-16 „Kasse nicht erreichbar“ war nicht testbar. | `IKasse` als HTTP-Schnittstelle umgesetzt (`KassenApi` / `HttpKasse`), Variante „zwei Picos“ als Build-Umgebung `pico_schranke`. | alle |
| A-2 | S/T | **Bezahlen per GET möglich:** Alle Routen waren mit `server.on()` ohne Methode registriert. Ein Link oder ein Prefetch des Browsers auf `/api/zahlen?...&ergebnis=ok` hätte bezahlt. Test S-23 schlug mit dem alten Stand fehl. | Behoben: `/api/zahlen` und `/api/test/einfahrtszeit` nur noch mit `POST`, sonst 405. Webseite verwendet bereits POST. | S-23, S-14 |
| A-3 | S | Unbekannte URLs lieferten `404 text/plain`. Ein Client, der nur den Statuscode prüft, hätte eine **falsche URL als „Fahrzeug unbekannt“** gewertet. | Spezifiziert: „unbekannt“ nur bei `404` **und** `"fehler":"unbekannt"`. Unter `/api/v1/` gibt es ein JSON-404 `nicht_gefunden`. | S-15, C-05 |
| A-4 | S | Die bestehende Kassen-API meldet Fehler mit **Status 200** und `{"ok":false}`. | Für die Weboberfläche bewusst belassen (Kompatibilität). Die neue v1-Schnittstelle verwendet korrekte Statuscodes. | – |
| A-5 | S | Die Schranke **ignorierte den Rückgabewert** von `ausfahren()`. Lokal war er nie `false`, über HTTP kann das Austragen scheitern → Fahrzeug bliebe eingetragen, Belegungsanzeige falsch. | Entscheid: Schranke öffnet trotzdem (Bezahlung ist bestätigt), Warnung im Protokoll. **Offen:** Das Personal kann ein Fahrzeug noch nicht von Hand austragen. | C-47 |
| A-6 | S | Die Kasse prüfte beim Austragen **nicht**, ob bezahlt wurde – das machte nur die Schranke. Über HTTP könnte jeder Client ein unbezahltes Fahrzeug austragen. | `POST /ausfahrt` prüft selbst und antwortet `409 nicht_bezahlt`. | S-22 |
| A-7 | S | Kennzeichen hatten **keine Längenbegrenzung**; Leerzeichen an beliebiger Stelle (`Z H 1 2 3`) werden akzeptiert. | Höchstens 32 Zeichen spezifiziert und umgesetzt. Die Leerzeichen-Regel bewusst belassen (Kamera-/Tippfehler), aber spezifiziert. | S-30, S-34 |
| A-8 | T | Eine **offene, leere Verbindung blockierte den Simulator** vollständig (S-54 schlug fehl, Timeout 10 s). | Fehler im Testwerkzeug, nicht in der Kasse: Im Quellcode des Pico-WebServers geprüft, dass er solche Verbindungen nach 30 ms verwirft. Simulator angepasst (ein Thread pro Verbindung, Kasse weiterhin streng nacheinander). | S-54 |
| A-9 | S | Eine automatische **Wiederholung von POST** wäre gefährlich: Ist die Einfahrt schon gespeichert und nur die Antwort verloren, liefert die Wiederholung `409 bereits_im_parkhaus` → Schranke bleibt zu. | Spezifiziert: Nur GET wird (1×) wiederholt, POST nie. | C-23 – C-26 |
| A-10 | S | Bei **jeder** Störung zeigt das Display „Störung – Kasse nicht erreichbar“, auch bei HTTP 500 oder kaputtem JSON. | Belassen (für den Fahrer genügt es), der genaue Grund steht im Protokoll. | C-43 |
| A-11 | S | Unser JSON-Leser kennt nur **flache Objekte**. Ein zusätzliches Feld mit Array in einer Antwort würde die ganze Antwort ungültig machen. | Als Einschränkung spezifiziert (Erweiterungen nur mit flachen Feldern, sonst `/api/v2/`). | C-13, S-16 |
| A-12 | S | Die Schrankenwebseite fragt alle paar Sekunden den Status ab; jede Abfrage löst über HTTP ein `GET /frei` bei der Kasse aus. | Offen (Risiko bei vielen Browsern). Möglich: Wert einige Sekunden zwischenspeichern. | – |

**Im finalen Testlauf** (Kap. 6) entsprachen Kasse und Schranke der Spezifikation: keine offenen Abweichungen.

**Nicht getestet** wurde die Übertragung über echtes WLAN zwischen zwei Picos: Der Server wurde mit dem Simulator getestet (gleiche Kassen-Logik und Kassen-API, aber anderer HTTP-Server als der WebServer des Pico), `PicoHttpClient` (HTTPClient des Pico) nur gebaut. Die Server-Tests lassen sich mit `KASSE_URL` unverändert gegen den Pico ausführen; die Testfälle dafür sind in Kap. 6.5 vorbereitet.

**Gegenseitig testen (optional):** Den Austausch der Spezifikation mit einer anderen Gruppe haben wir nicht durchgeführt. Damit eine andere Gruppe unsere Kasse testen kann, genügen Kapitel 2 und der Kassen-Simulator (`tools/kassen-simulator`), der ohne Pico auf jedem PC läuft.

## 8 Fazit

Vorher war die Schnittstelle zwischen Schranke und Kasse nur ein C++-Interface; alles, was mit HTTP zu tun hat (`main.cpp`), war ungetestet. Schon das **genaue Spezifizieren** hat die meisten Lücken gezeigt: Was ist ein gültiges Kennzeichen, was passiert bei einer falschen Methode, wann ist ein 404 „unbekannt“, darf eine Anfrage wiederholt werden?

Durch die Schnittstellentests **neu entdeckt** wurden vor allem:

- **Bezahlen per GET** (A-2) – ein echter Fehler im bestehenden Code, der mit den bisherigen Tests nicht auffallen konnte, weil diese die Kasse direkt aufrufen und nie über HTTP.
- Die Schranke hat **Fehler beim Austragen verschluckt** (A-5) und die Kasse hat **Bezahlung beim Austragen nicht selbst geprüft** (A-6). Beides war harmlos, solange alles auf einem Pico lief, wird über ein Netzwerk aber zum Problem.
- Ein **404 ist nicht gleich „unbekannt“** (A-3) und **POST darf nicht wiederholt werden** (A-9) – beides hätte ohne Spezifikation zu einer falsch offenen oder falsch geschlossenen Schranke führen können.

Bewährt hat sich die Trennung aus dem Tipp der Aufgabe: Weil das Auswerten der Antwort (`werteBezahltAus()` usw.) vom HTTP-Aufruf getrennt ist, konnten wir **jede denkbare Antwort** der Kasse – auch Timeouts und kaputtes JSON – ohne WLAN in Millisekunden testen. Ebenso hat sich ausgezahlt, dass Pico und Simulator denselben `KassenApi`-Code verwenden: Die Black-Box-Tests prüfen damit die echte Logik, nicht eine Nachbildung.

Was die Tests nicht ersetzen: einen Lauf mit zwei echten Picos über WLAN (Antwortzeiten, Verbindungsabbrüche). Dafür sind die Server-Tests vorbereitet (`KASSE_URL`).

## 9 Abgleich mit dem Auftrag

| Verlangt im Auftrag A07-01 | Erfüllt in |
|---|---|
| Gruppenmitglieder, Mitwirkung erkennbar | Deckblatt |
| Spezifikation: URL und Methode, Parameter/Body (Format, Typ, Pflicht, erlaubte Werte) | 2.1, 2.3, 2.5 |
| Spezifikation: Response-Body mit allen Feldern und Datentypen, Statuscodes und Fehlerantworten, Beispiele | 2.2, 2.4, 2.5 |
| Verhalten der Schranke bei allen Antworten festgelegt (zu? Fehleranzeige? Wiederholung?) | 2.7 |
| Server: Positivtests (bezahlt, eingefahren aber nicht bezahlt) | S-01 – S-07 |
| Server: Negativtests (unbekannt, fehlender/leerer Parameter, falsche Methode, unbekannte URL, ungültiges JSON) | S-10 – S-23 |
| Server: Grenzwerte (langes Kennzeichen, Sonderzeichen/Umlaute, Gross-/Kleinschreibung, Leerzeichen) | S-30 – S-35 |
| Server: Format (Content-Type, alle Felder, Datentypen `true` statt `"true"`) | S-40 – S-44 |
| Server: Robustheit (viele Anfragen, Anfrage während einer Bezahlung) | S-50 – S-54 |
| Server: wiederholbar, bekannter Ausgangszustand | Kap. 3, `POST /api/v1/test/reset` |
| Client: `bezahlt: true/false`, Fehlercodes 400/404/500, kein JSON / Feld fehlt, Timeout / nicht erreichbar | C-01 – C-13, C-40 – C-49 |
| Client: Auswerten vom HTTP-Aufruf getrennt, Tests ohne WLAN | Kap. 1, 4, 5.4 |
| Werkzeug und Anleitung zur Ausführung | 5.1, 5.2 |
| Auszüge aus dem Testcode beider Seiten | 5.3, 5.4 |
| Testprotokoll: Datum, Version, Tester, erwartet/tatsächlich/Status, Zusammenfassung | 6.1 – 6.4 |
| Gefundene Fehler und Abweichungen, Umgang damit | 7 |
| Fazit: was vorher unentdeckt war | 8 |
| Gegenseitig testen (optional) | nicht durchgeführt, siehe 7 |

