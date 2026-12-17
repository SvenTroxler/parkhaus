## 2 Spezifikation

### 2.1 Überblick

Die Kasse ist der Server, der Schranken-Pico ist der Client. Die Verbindung läuft über HTTP/1.1, Port 80, ohne Verschlüsselung und ohne Login. Die Basis-URL ist `http://192.168.42.1`, das ist der Kassen-Pico, der das WLAN `Parkhaus-Troxler-Traut` aufspannt. Alle Pfade beginnen mit `/api/v1/`.

| Methode | Pfad | Zweck | Aufruf durch |
|---|---|---|---|
| GET | `/api/v1/bezahlt?kz=...` | Wurde bezahlt? | Ausfahrt |
| GET | `/api/v1/frei` | Freie Plätze | Einfahrt (Display) |
| POST | `/api/v1/einfahrt` | Auto eintragen | Einfahrt |
| POST | `/api/v1/ausfahrt` | Bezahltes Auto austragen | Ausfahrt |
| POST | `/api/v1/test/reset` | Parkhaus leeren (nur Testmodus) | Tests |

### 2.2 Format

- Alle Antworten sind JSON (`Content-Type: application/json`, `Cache-Control: no-store`), auch Fehler.
- Booleans sind `true`/`false`, nicht `"true"`. Beträge sind Ganzzahlen in Rappen.
- POST schickt den Body als JSON mit `Content-Type: application/json`, sonst kommt 415. Der Body ist ein flaches Objekt ohne verschachtelte Objekte oder Arrays und höchstens 512 Byte gross (sonst 413). Unbekannte Felder werden ignoriert.
- Geprüft wird in dieser Reihenfolge: Methode, Content-Type, Grösse, JSON, `kz`, `manuell`. Gemeldet wird nur der erste Fehler.

### 2.3 Kennzeichen (`kz`)

Ein Kennzeichen hat 2 bis 3 Buchstaben und eine Zahl von 1 bis 999999 ohne führende Null, z.B. `ZH 1`, `ZH 999999`, `ABC 1`. Gross-/Kleinschreibung und Leerzeichen spielen keine Rolle (`zh123456` ist gültig). Erlaubt sind höchstens 32 Zeichen. Sonderzeichen und Umlaute (`ZÜ 123`, `ZH-123`) sind ungültig. Leer oder nur Leerzeichen gilt als fehlend.

Die Kasse schreibt das Kennzeichen immer gleich zurück: Grossbuchstaben, ein Leerzeichen, Zahl (`ZH 123456`).

### 2.4 Fehler

Jeder Fehler hat die Form `{"fehler": "<code>", "text": "<Beschreibung>"}`. Für das Programm zählt nur `fehler`.

| Status | `fehler` | Wann |
|---|---|---|
| 400 | `kz_fehlt` | `kz` fehlt, ist `null` oder leer |
| 400 | `kz_ungueltig` | `kz` kein String, zu lang oder falsches Format |
| 400 | `json_ungueltig` | Body ist kein gültiges JSON-Objekt |
| 400 | `manuell_ungueltig` | `manuell` ist nicht `true`/`false` |
| 404 | `unbekannt` | Auto ist nicht im Parkhaus |
| 404 | `nicht_gefunden` | unbekannte URL unter `/api/v1/` |
| 405 | `methode` | falsche Methode, Header `Allow` nennt die richtige |
| 409 | `bereits_im_parkhaus` / `voll` / `nicht_bezahlt` | siehe Endpunkte |
| 413 | `zu_gross` | Body grösser als 512 Byte |
| 415 | `content_type` | POST ohne `application/json` |
| 500 | `intern` | unerwarteter Fehler |

Andere Pfade (z.B. `/api/bezahlt` ohne `v1`) beantwortet der WebServer mit 404 und `text/plain`. Darum darf der Client ein 404 nur dann als "unbekannt" werten, wenn `"fehler":"unbekannt"` drinsteht.

### 2.5 Endpunkte

#### 2.5.1 GET /api/v1/bezahlt

Parameter `kz` (Query, Pflicht). Antwort 200: `kz` (String), `bezahlt` (Boolean), `gebuehr` (Ganzzahl, Rappen). `gebuehr` ist die offene Gebühr oder, wenn schon bezahlt, der bezahlte Betrag (CHF 2.00 pro angefangene Stunde, max. CHF 20.00 pro Tag). Fehler: 400 `kz_fehlt`/`kz_ungueltig`, 404 `unbekannt`, 405.

```http
GET /api/v1/bezahlt?kz=ZH%20123456
-> 200 {"kz":"ZH 123456","bezahlt":true,"gebuehr":400}

GET /api/v1/bezahlt?kz=LU%204711
-> 404 {"fehler":"unbekannt","text":"Fahrzeug nicht im Parkhaus"}
```

#### 2.5.2 GET /api/v1/frei

Keine Parameter. Antwort 200: `frei` und `kapazitaet` (Ganzzahlen).

```http
GET /api/v1/frei
-> 200 {"frei":2,"kapazitaet":3}
```

#### 2.5.3 POST /api/v1/einfahrt

Body: `kz` (String, Pflicht), `manuell` (Boolean, optional, Standard `false`, `true` = vom Personal erfasst). Antwort 200: `kz`, `manuell`, `frei`. Fehler: 409 `bereits_im_parkhaus`, 409 `voll`, 400/413/415 wie in 2.4, 405.

```http
POST /api/v1/einfahrt   {"kz":"ZH 123456","manuell":false}
-> 200 {"kz":"ZH 123456","manuell":false,"frei":2}
```

#### 2.5.4 POST /api/v1/ausfahrt

Body: `kz` (String, Pflicht). Es werden nur bezahlte Autos ausgetragen. Antwort 200: `kz`, `ausgefahren` (true), `frei`. Fehler: 409 `nicht_bezahlt` (Auto bleibt eingetragen), 404 `unbekannt`, 400/405/413/415.

```http
POST /api/v1/ausfahrt   {"kz":"ZH 123456"}
-> 200 {"kz":"ZH 123456","ausgefahren":true,"frei":3}
```

#### 2.5.5 POST /api/v1/test/reset

Gibt es nur im Testmodus (`TESTMODUS` in `config.h`, beim Simulator immer an). Danach ist das Parkhaus leer. Ohne Testmodus kommt 404.

```http
POST /api/v1/test/reset
-> 200 {"ok":true,"frei":3}
```

#### 2.5.6 Bestehende Endpunkte der Kassen-Webseite

Diese gehören nicht zur Schnittstelle der Schranke. Die Tests brauchen sie aber, um Testdaten anzulegen. Aus Kompatibilitätsgründen geben sie immer 200 zurück, mit `{"ok":true,...}` oder `{"ok":false,"grund":...}`. Sie gehen nur mit POST, sonst kommt 405.

```http
POST /api/zahlen?kz=ZH%20123456&art=twint&ergebnis=ok
-> 200 {"ok":true,"betrag":200}

POST /api/test/einfahrtszeit?kz=ZH%20123456&minuten=61   (Testmodus)
-> 200 {"ok":true}
```

### 2.6 Weitere Anforderungen

- Antwortzeit unter 100 ms, im schlimmsten Fall 1 s.
- Die Kasse bearbeitet eine Anfrage nach der anderen. Auch bei mehreren Clients gleichzeitig muss jede Antwort richtig sein.
- Eine offene Verbindung ohne Daten darf andere Anfragen nicht blockieren.
- Eine Zahlung gilt sofort: Nach der Antwort von `/api/zahlen` liefert `/bezahlt` nur noch `true`.

### 2.7 Verhalten der Schranke

Im Zweifel bleibt die Schranke zu. Jede Antwort, die nicht zur Spezifikation passt, gilt als Störung.

| Antwort der Kasse | Schranke | Anzeige |
|---|---|---|
| `bezahlt: true` | öffnet, dann `POST /ausfahrt` | "ZH 123456 – gute Fahrt!" |
| `bezahlt: false` | zu | "Bitte zuerst an der Kasse bezahlen" |
| 404 `unbekannt` | zu | "Fahrzeug unbekannt – bitte Hilfe-Taste drücken" |
| anderer Status, kein JSON, Feld fehlt, falscher Typ, anderes `kz` | zu | "Störung – Kasse nicht erreichbar" |
| Timeout (2 s) oder keine Verbindung | zu | Störung |
| Einfahrt 409 `voll` / `bereits_im_parkhaus` | zu | "BESETZT – Parkhaus voll" / "... ist bereits im Parkhaus" |
| `bezahlt: true`, aber `/ausfahrt` klappt nicht | öffnet trotzdem | Warnung im Protokoll |

- GET wird bei Timeout oder fehlender Verbindung einmal wiederholt. Die längste Wartezeit ist also 4 s.
- POST wird nie wiederholt, weil die Einfahrt sonst doppelt ankommen könnte.
- Jede Störung wird mit Grund und HTTP-Status ins Protokoll geschrieben.
- Nach 15 s verschwindet die Meldung. Danach kann man es nochmals versuchen oder die Hilfe-Taste drücken.
