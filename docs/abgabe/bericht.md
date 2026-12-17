<div class="titel" markdown="1">

# Schnittstellen testen Parksystem

A07-01, Schnittstelle zwischen Schranke und Kasse

| | |
|---|---|
| **Gruppe** | Sven Troxler, Lukas Traut |
| **Datum** | {{DATUM}} |
| **Repository** | github.com/SvenTroxler/parkhaus, Branch `schnittstellen` |

### Mitwirkung

| Teil | Wer |
|---|---|
| Spezifikation | Sven Troxler (Endpunkte, Fehlercodes), Lukas Traut (Verhalten der Schranke) |
| Server-Seite: Kassen-API, Simulator, pytest | Sven Troxler |
| Client-Seite: HttpKasse, Test Doubles, Unity | Lukas Traut |
| Testprotokoll, Abweichungen, Fazit | beide |

</div>

<div class="inhalt" markdown="1">

**Inhalt**

| | | |
|---|---|--:|
| 1 | Ausgangslage | {{SEITE:1 Ausgangslage}} |
| 2 | Spezifikation | {{SEITE:2 Spezifikation}} |
| 3 | Testfälle Server-Seite (Kasse) | {{SEITE:3 Testfälle Server-Seite (Kasse)}} |
| 4 | Testfälle Client-Seite (Schranke) | {{SEITE:4 Testfälle Client-Seite (Schranke)}} |
| 5 | Werkzeuge und Testcode | {{SEITE:5 Werkzeuge und Testcode}} |
| 6 | Testprotokoll | {{SEITE:6 Testprotokoll}} |
| 7 | Fehler und Abweichungen | {{SEITE:7 Fehler und Abweichungen}} |
| 8 | Fazit | {{SEITE:8 Fazit}} |

</div>

## 1 Ausgangslage

Bei uns lief bis jetzt alles auf einem einzigen Pico. Die Schranke hat die Kasse direkt im Code aufgerufen (über das Interface `IKasse` aus der Aufgabe Test Doubles). Eine HTTP-Schnittstelle gab es also gar nicht, darum hatten wir TF-16 (Kasse nicht erreichbar) als "entfällt" markiert.

Für diese Aufgabe haben wir `IKasse` über HTTP umgesetzt. So können Kasse und Schranke auch auf zwei Picos laufen:

- **Kasse (Server):** `KassenApi` in `lib/parksystem` beantwortet die Anfragen. Auf dem Pico hängt sie am WebServer, auf dem PC an einem kleinen Simulator (`tools/kassen-simulator`). Beide verwenden denselben Code.
- **Schranke (Client):** `HttpKasse` schickt die Anfragen und wertet die Antworten aus. Das Auswerten ist vom eigentlichen HTTP-Aufruf getrennt, damit wir es ohne WLAN testen können.

Normal läuft weiterhin alles auf einem Pico (`pio run -e pico`). Für zwei Picos gibt es die Umgebung `pio run -e pico_schranke`.

{{SPEZIFIKATION}}

## 3 Testfälle Server-Seite (Kasse)

Die Kasse testen wir als Black Box nur über HTTP mit pytest und requests. Vor jedem Test setzen wir sie mit `POST /api/v1/test/reset` zurück (leeres Parkhaus, 3 Plätze). Testdaten legen wir auch über die Schnittstelle an. So sind die Tests wiederholbar.

"Var." ist die Anzahl Eingaben bei parametrisierten Tests.

{{SERVER_TESTFAELLE}}

## 4 Testfälle Client-Seite (Schranke)

Für die Schranke haben wir die Tests aus A02-01 erweitert. Der neue `StubHttpClient` gibt die Antworten der Kasse vor, auch solche, die die echte Kasse nie schickt (500, kaputtes JSON, Timeout). Er merkt sich ausserdem alle Anfragen. `MerkProtokoll` speichert, was ins Protokoll geschrieben wurde. Servo und Uhr ersetzen wir wie bisher mit `MockAntrieb` und `FakeUhr`.

{{CLIENT_TESTFAELLE}}

## 5 Werkzeuge und Testcode

Server: **pytest + requests**. Die Testfälle sind Code, lassen sich einfach wiederholen und parametrisieren. Ohne Pico laufen sie gegen den Simulator, mit `KASSE_URL` gegen den echten Pico.
Client: **PlatformIO native + Unity**, wie schon in A02-01.

```powershell
python -m pip install pytest requests
python -m pytest tests/schnittstelle -v          # Kasse, Simulator startet automatisch
$env:KASSE_URL = "http://192.168.42.1"           # optional: echter Kassen-Pico
pio test -e native -v                             # Schranke + alle alten Tests
```

Zurücksetzen vor jedem Test (`conftest.py`):

{{CODE:tests/schnittstelle/conftest.py:@pytest.fixture\ndef api:py}}

Abfragen während einer Bezahlung:

{{CODE:tests/schnittstelle/test_kasse_api.py:def test_S52_:py}}

Auswerten der Antwort auf der Schranke (`http_kasse.cpp`):

{{CODE:lib/parksystem/src/http_kasse.cpp:Bezahlstatus werteBezahltAus:cpp}}

Verschiedene Störungen, die Schranke muss immer zu bleiben:

{{CODE:test/test_http_kasse/test_http_kasse.cpp:void test_C43_:cpp}}

## 6 Testprotokoll

{{PROTOKOLL}}

### 6.5 Test mit zwei Picos

Diesen Test konnten wir noch nicht machen, weil wir die zwei Picos nicht gleichzeitig hatten. Geplant ist:

| ID | Testfall | Erwartet | Status |
|---|---|---|:-:|
| H-01 | Server-Tests mit `KASSE_URL` gegen den Kassen-Pico | alle OK | offen |
| H-02 | Einfahrt am Schranken-Pico | Schranke öffnet, Auto erscheint in der Kasse | offen |
| H-03 | Ausfahrt ohne und mit Bezahlung | zuerst zu, nach der Zahlung offen | offen |
| H-04 | Kassen-Pico ausschalten, dann Ausfahrt (TF-16) | Schranke bleibt zu, Anzeige "Störung" | offen |

## 7 Fehler und Abweichungen

S = beim Spezifizieren gefunden, T = beim Testen gefunden.

| Nr. | | Problem | Was wir gemacht haben | Test |
|---|:-:|---|---|---|
| A-1 | S | Es gab keine HTTP-Schnittstelle zwischen Schranke und Kasse. | `KassenApi` und `HttpKasse` gebaut. | alle |
| A-2 | T | Man konnte per GET bezahlen, z.B. mit einem Link auf `/api/zahlen?...&ergebnis=ok`. S-23 ist mit dem alten Code fehlgeschlagen. | Behoben, jetzt nur noch POST. | S-23 |
| A-3 | S | Eine falsche URL gibt 404 zurück. Ein Client hätte das als "Fahrzeug unbekannt" verstehen können. | "Unbekannt" gilt nur bei 404 mit `"fehler":"unbekannt"`. | S-15, C-05 |
| A-4 | S | Die Schranke hat nicht geprüft, ob das Austragen geklappt hat. | Schranke öffnet trotzdem (es ist ja bezahlt), schreibt aber eine Warnung ins Protokoll. | C-47 |
| A-5 | S | Die Kasse hat beim Austragen nicht selbst geprüft, ob bezahlt wurde. | `/ausfahrt` gibt jetzt 409 `nicht_bezahlt`. | S-22 |
| A-6 | S | Wenn man POST wiederholt, kann eine Einfahrt doppelt ankommen. | Nur GET wird einmal wiederholt, POST nie. | C-23 bis C-26 |
| A-7 | S | Kennzeichen hatten keine maximale Länge. | Höchstens 32 Zeichen. | S-30 |
| A-8 | T | Eine offene Verbindung ohne Daten hat den Simulator blockiert (S-54). | Fehler im Simulator, nicht in der Kasse. Der WebServer vom Pico bricht solche Verbindungen nach 30 ms ab. Simulator angepasst. | S-54 |
| A-9 | S | Die bestehende Kassen-API der Webseite meldet Fehler mit Status 200. | So gelassen, damit die Webseite weiter funktioniert. Die neue API hat richtige Statuscodes. | – |

Im letzten Testlauf gab es keine Abweichungen mehr. Nicht getestet ist die Verbindung über echtes WLAN (siehe 6.5). Die Aufgabe "gegenseitig testen" haben wir nicht gemacht.

## 8 Fazit

Vorher war die Schnittstelle nur ein C++-Interface und der ganze HTTP-Teil in `main.cpp` war ungetestet. Schon beim Schreiben der Spezifikation sind viele Fragen aufgekommen, an die wir vorher nicht gedacht hatten, z.B. wann ein 404 "unbekannt" bedeutet oder ob man eine Anfrage wiederholen darf.

Neu gefunden haben wir vor allem, dass man per GET bezahlen konnte (A-2). Das konnte mit den alten Tests nicht auffallen, weil diese die Kasse direkt aufrufen und nie über HTTP. Auch A-4 und A-5 waren mit einem Pico kein Problem, mit zwei Picos über WLAN aber schon.

Geholfen hat, dass das Auswerten der Antwort vom HTTP-Aufruf getrennt ist. So konnten wir Timeouts und kaputtes JSON testen, ohne dass die echte Kasse solche Fehler machen muss. Was noch fehlt, ist ein Test mit zwei echten Picos.
