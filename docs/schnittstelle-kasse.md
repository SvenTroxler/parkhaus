## 2 Spezifikation der Schnittstelle Schranke ↔ Kasse

Version **1** der Schnittstelle (Pfadpräfix `/api/v1/`). Diese Spezifikation reicht aus, um ohne unseren Code einen Client (Schranke) oder einen Server (Kasse) zu schreiben.

### 2.1 Überblick und Verbindung

| | |
|---|---|
| **Server** | Kasse (Kassen-Pico, im Test der Kassen-Simulator auf dem PC) |
| **Client** | Schranken-Pico (Einfahrts- und Ausfahrtsschranke) |
| **Transport** | HTTP/1.1 über WLAN, Port 80, keine Verschlüsselung, keine Authentifizierung |
| **Basis-URL** | `http://192.168.42.1` (der Kassen-Pico spannt das WLAN `Parkhaus-Troxler-Traut` auf) |
| **Zeichensatz** | UTF-8; Query-Parameter URL-kodiert (Leerzeichen als `%20` oder `+`) |
| **Zeit** | Optionaler Query-Parameter `t` (Unix-Zeit in Sekunden) stellt die Uhr der Kasse; die Schranke sendet ihn nicht. |

| Methode | Pfad | Zweck | Wer ruft auf |
|---|---|---|---|
| `GET` | `/api/v1/bezahlt?kz=…` | Wurde für das Kennzeichen bezahlt? | Ausfahrtsschranke |
| `GET` | `/api/v1/frei` | Freie Plätze für das Display | Einfahrtsschranke |
| `POST` | `/api/v1/einfahrt` | Fahrzeug eintragen | Einfahrtsschranke |
| `POST` | `/api/v1/ausfahrt` | Bezahltes Fahrzeug austragen | Ausfahrtsschranke |
| `POST` | `/api/v1/test/reset` | Parkhaus leeren (nur Testmodus) | Testskripte |

### 2.2 Allgemeine Regeln zum Format

- Jede Antwort unter `/api/v1/` hat den Header `Content-Type: application/json` und `Cache-Control: no-store` – **auch** im Fehlerfall.
- Antworten sind immer **ein JSON-Objekt**. Booleans sind `true`/`false` (nicht `"true"`), Zahlen sind Ganzzahlen ≥ 0 (Beträge in **Rappen**).
- `POST`-Anfragen senden den Body als JSON mit `Content-Type: application/json` (optional `; charset=utf-8`). Anderer oder fehlender Content-Type → **415** `content_type`.
- Der Request-Body ist ein **flaches** JSON-Objekt (Werte: String, Zahl, `true`/`false`, `null`). Verschachtelte Objekte oder Arrays sind nicht erlaubt (→ 400 `json_ungueltig`). Unbekannte (flache) Felder werden ignoriert. Höchstens 512 Byte (sonst **413** `zu_gross`).
- Reihenfolge der Prüfungen bei `POST`: Methode → Content-Type → Grösse → JSON → `kz` → `manuell` → Fachlogik. Es wird immer nur der **erste** Fehler gemeldet.

### 2.3 Kennzeichen (`kz`)

| Regel | Beispiel |
|---|---|
| 2–3 Buchstaben (Kanton) + Zahl 1–999 999 ohne führende Null | `ZH 1`, `ZH 999999`, `ABC 1` |
| Gross-/Kleinschreibung egal, Leerzeichen an beliebiger Stelle werden ignoriert | `zh123456`, ` ZH  123456 ` |
| Höchstens **32 Zeichen** (inkl. Leerzeichen) | 33 Zeichen → `kz_ungueltig` |
| Keine Sonderzeichen, Umlaute, Tabs, Bindestriche | `ZÜ 123`, `ZH-123` → `kz_ungueltig` |
| Leer oder nur Leerzeichen gilt als „fehlt“ | `""`, `"   "` → `kz_fehlt` |

Die Kasse **normalisiert** das Kennzeichen: Grossbuchstaben, genau ein Leerzeichen zwischen Buchstaben und Zahl (`zh123456` → `ZH 123456`). In Antworten steht immer die normalisierte Form. Die Schranke sendet bereits normalisierte Kennzeichen.

### 2.4 Fehlerantworten

Jede Fehlerantwort hat genau zwei Felder:

```json
{ "fehler": "<code>", "text": "<Beschreibung für Menschen>" }
```

Massgebend ist `fehler` (stabil, maschinenlesbar). `text` darf sich ändern.

| HTTP-Status | `fehler` | Bedeutung |
|---|---|---|
| 400 Bad Request | `kz_fehlt` | `kz` fehlt, ist `null`, leer oder nur Leerzeichen |
| 400 Bad Request | `kz_ungueltig` | `kz` ist kein String, länger als 32 Zeichen oder im falschen Format |
| 400 Bad Request | `json_ungueltig` | Body ist kein gültiges, flaches JSON-Objekt |
| 400 Bad Request | `manuell_ungueltig` | `manuell` ist nicht `true`/`false` |
| 404 Not Found | `unbekannt` | Fahrzeug ist nicht im Parkhaus |
| 404 Not Found | `nicht_gefunden` | Unbekannte URL unter `/api/v1/` |
| 405 Method Not Allowed | `methode` | Falsche HTTP-Methode; Header `Allow` nennt die erlaubte |
| 409 Conflict | `bereits_im_parkhaus` | Einfahrt: Kennzeichen ist schon eingetragen |
| 409 Conflict | `voll` | Einfahrt: kein Platz frei |
| 409 Conflict | `nicht_bezahlt` | Ausfahrt: Parkgebühr noch nicht bezahlt |
| 413 Payload Too Large | `zu_gross` | Body grösser als 512 Byte |
| 415 Unsupported Media Type | `content_type` | `POST` ohne `Content-Type: application/json` |
| 500 Internal Server Error | `intern` | Unerwarteter Fehler der Kasse |

Pfade ausserhalb der Kassen-API (alles ausser `/api/v1/…`, `/api/zahlen`, `/api/test/einfahrtszeit`, z.B. `/api/bezahlt` ohne `v1`) beantwortet der Webserver mit `404` und `text/plain` „Nicht gefunden“. Ein Client darf ein `404` deshalb **nur** mit `"fehler":"unbekannt"` als „Fahrzeug unbekannt“ werten.

### 2.5 Endpunkte

#### 2.5.1 `GET /api/v1/bezahlt` – Bezahlstatus abfragen

| Parameter | Ort | Typ | Pflicht | Erlaubte Werte |
|---|---|---|---|---|
| `kz` | Query | String | ja | Kennzeichen nach 2.3, URL-kodiert |

| Fall | Status | Body |
|---|---|---|
| Fahrzeug im Parkhaus | 200 | `{"kz": String, "bezahlt": Boolean, "gebuehr": Ganzzahl}` |
| Fahrzeug nicht im Parkhaus | 404 | `{"fehler":"unbekannt", …}` |
| `kz` fehlt/leer | 400 | `{"fehler":"kz_fehlt", …}` |
| `kz` ungültig | 400 | `{"fehler":"kz_ungueltig", …}` |
| andere Methode als GET | 405 | `{"fehler":"methode", …}`, Header `Allow: GET` |

`gebuehr`: Wenn `bezahlt` = `false` die aktuell geschuldete Gebühr (CHF 2.00 pro angefangene Stunde, max. CHF 20.00 pro 24 h), sonst der bezahlte Betrag – jeweils in Rappen.

```http
GET /api/v1/bezahlt?kz=ZH%20123456 HTTP/1.1

HTTP/1.1 200 OK
Content-Type: application/json

{"kz":"ZH 123456","bezahlt":true,"gebuehr":400}
```

```http
GET /api/v1/bezahlt?kz=LU%204711 HTTP/1.1

HTTP/1.1 404 Not Found
{"fehler":"unbekannt","text":"Fahrzeug nicht im Parkhaus"}
```

#### 2.5.2 `GET /api/v1/frei` – freie Plätze

Keine Parameter. Antwort 200: `{"frei": Ganzzahl ≥ 0, "kapazitaet": Ganzzahl}`. Andere Methode → 405 (`Allow: GET`).

```http
GET /api/v1/frei HTTP/1.1

HTTP/1.1 200 OK
{"frei":2,"kapazitaet":3}
```

#### 2.5.3 `POST /api/v1/einfahrt` – Fahrzeug eintragen

| Feld (Body) | Typ | Pflicht | Bedeutung |
|---|---|---|---|
| `kz` | String | ja | Kennzeichen nach 2.3 |
| `manuell` | Boolean | nein (Standard `false`) | `true`, wenn das Personal das Kennzeichen erfasst hat (AK 6.3) |

| Fall | Status | Body |
|---|---|---|
| eingetragen | 200 | `{"kz": String, "manuell": Boolean, "frei": Ganzzahl}` |
| schon im Parkhaus | 409 | `{"fehler":"bereits_im_parkhaus", …}` |
| Parkhaus voll | 409 | `{"fehler":"voll", …}` |
| Body-/Formatfehler | 400 / 413 / 415 | siehe 2.4 |
| andere Methode als POST | 405 | `Allow: POST` |

```http
POST /api/v1/einfahrt HTTP/1.1
Content-Type: application/json

{"kz":"ZH 123456","manuell":false}

HTTP/1.1 200 OK
{"kz":"ZH 123456","manuell":false,"frei":2}
```

#### 2.5.4 `POST /api/v1/ausfahrt` – Fahrzeug austragen

Body `{"kz": String}` (Pflicht). Die Kasse trägt nur **bezahlte** Fahrzeuge aus.

| Fall | Status | Body |
|---|---|---|
| ausgetragen | 200 | `{"kz": String, "ausgefahren": true, "frei": Ganzzahl}` |
| nicht bezahlt | 409 | `{"fehler":"nicht_bezahlt", …}` (Fahrzeug bleibt eingetragen) |
| unbekannt | 404 | `{"fehler":"unbekannt", …}` |
| Body-/Formatfehler, falsche Methode | 400 / 405 / 413 / 415 | siehe 2.4 |

```http
POST /api/v1/ausfahrt HTTP/1.1
Content-Type: application/json

{"kz":"ZH 123456"}

HTTP/1.1 200 OK
{"kz":"ZH 123456","ausgefahren":true,"frei":3}
```

#### 2.5.5 `POST /api/v1/test/reset` – bekannter Ausgangszustand

Nur wenn die Kasse im **Testmodus** läuft (`TESTMODUS` in `include/config.h`, im Simulator immer). Entfernt alle Fahrzeuge. Antwort 200: `{"ok":true,"frei":3}`. Ohne Testmodus: 404 `nicht_gefunden`.

```http
POST /api/v1/test/reset HTTP/1.1

HTTP/1.1 200 OK
{"ok":true,"frei":3}
```

#### 2.5.6 Bestehende Endpunkte der Kassen-Weboberfläche

Nicht Teil der Schranken-Schnittstelle, werden aber von den Tests zum Herstellen von Testdaten benutzt. Sie liefern aus Kompatibilität mit der Webseite immer Status 200 mit `{"ok":true,…}` bzw. `{"ok":false,"grund":…}`.

| Methode | Pfad | Parameter (Query) | Antwort |
|---|---|---|---|
| `POST` | `/api/zahlen` | `kz`, `art` = `kreditkarte`\|`twint`, `ergebnis` = `ok`\|`fehler` | `{"ok":true,"betrag":400}` |
| `POST` | `/api/test/einfahrtszeit` (Testmodus) | `kz`, `minuten` | `{"ok":true}` |

```http
POST /api/zahlen?kz=ZH%20123456&art=twint&ergebnis=ok HTTP/1.1

HTTP/1.1 200 OK
{"ok":true,"betrag":200}
```

Andere Methoden → 405 (`Allow: POST`).

### 2.6 Nichtfunktionale Anforderungen

| Anforderung | Wert |
|---|---|
| Antwortzeit der Kasse | normal < 100 ms, höchstens 1 s |
| Gleichzeitige Clients | Die Kasse bearbeitet Anfragen **nacheinander**. Mehrere Clients gleichzeitig (Schranken, Browser) dürfen keine falschen oder fehlenden Antworten verursachen. |
| Offene, aber leere Verbindung | darf andere Anfragen nicht blockieren (der WebServer des Pico verwirft sie nach 30 ms, wenn ein anderer Client wartet, sonst nach 5 s) |
| Konsistenz | Eine Bezahlung ist sofort sichtbar: nach der Antwort von `/api/zahlen` liefert `/bezahlt` nur noch `true`. |

### 2.7 Verhalten der Schranke (Client) bei allen Antworten

Grundsatz: **Im Zweifel bleibt die Schranke zu** (sicherer Zustand). Jede Antwort, die nicht genau dieser Spezifikation entspricht, gilt als **Störung**.

| Situation | Schranke | Display | Wiederholung | Protokoll |
|---|---|---|---|---|
| `bezahlt: true` | öffnet, dann `POST /ausfahrt` | „ZH 123456 – gute Fahrt!“ | – | – |
| `bezahlt: false` | bleibt zu | „Bitte zuerst an der Kasse bezahlen“ | – | – |
| 404 mit `fehler: unbekannt` | bleibt zu | „Fahrzeug unbekannt – bitte Hilfe-Taste drücken“ | – | – |
| 400, 405, 409, 5xx, 404 ohne `unbekannt` | bleibt zu | „Störung – Kasse nicht erreichbar“ | nein | Grund + HTTP-Status |
| kein gültiges JSON, Feld fehlt, falscher Typ (`"true"` statt `true`), Antwort zu anderem `kz` | bleibt zu | Störung | nein | Grund |
| Timeout (2 s) oder keine Verbindung bei **GET** | bleibt zu | Störung | **1×** | Grund |
| Timeout / keine Verbindung bei **POST** | bleibt zu | Störung | **nie** (Einfahrt könnte schon gespeichert sein) | Grund |
| Einfahrt 409 `voll` / `bereits_im_parkhaus` | bleibt zu | „BESETZT – Parkhaus voll“ / „… ist bereits im Parkhaus“ | – | – |
| `bezahlt: true`, aber `POST /ausfahrt` scheitert | **öffnet trotzdem** (Bezahlung bestätigt, Fahrer nicht festhalten) | „… gute Fahrt!“ | nein | Warnung „nicht ausgetragen“ |
| `GET /frei` scheitert | – | Einfahrt zeigt „Störung – Kasse nicht erreichbar“ | 1× | Grund |

Eine Gesperrt-/Störungsmeldung verschwindet nach **15 s**; danach kann die Kamera das Fahrzeug erneut erfassen oder der Fahrer die Hilfe-Taste drücken. Längste Wartezeit an der Ausfahrt: 2 × 2 s = **4 s**.
