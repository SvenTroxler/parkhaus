# Code-Review Parksystem

Review des Stands nach „Test Doubles“ (Branch `testdoubles`, Commit `45f71fc`).
Vorgehen: gemeinsam Datei für Datei durchgegangen, die Autorin / der Autor der Datei hat den Code erklärt.
Zeilenangaben beziehen sich auf den Stand **vor** dem Refactoring.

Priorität: **H** = hoch (Lesbarkeit/Wartbarkeit deutlich besser), **M** = mittel, **N** = niedrig.
Status: ✅ umgesetzt (Branch `refactoring`), ❌ nicht umgesetzt (Begründung siehe unten).

## Findings

| # | Datei | Zeile | Kategorie | Problem | Vorschlag | Prio | Status |
|---|-------|-------|-----------|---------|-----------|------|--------|
| F1 | `lib/parksystem/src/gebuehr.h` | 13–18 | Magic Numbers | `60`, `1440`, `+ 59` – man muss nachrechnen, dass 1440 = Minuten pro Tag und `(rest + 59) / 60` = „angefangene Stunde aufrunden“ bedeutet. | Konstanten `SEKUNDEN_PRO_MINUTE`, `MINUTEN_PRO_STUNDE`, `MINUTEN_PRO_TAG` und Hilfsfunktion `angefangeneStunden()`. | H | ✅ |
| F2 | `lib/parksystem/src/gebuehr.h` | 17, 20 | Namen | `rest`, `restBetrag` sagen nicht, wovon es der Rest ist. | `minutenLetzterTag`, `betragLetzterTag`. | M | ✅ |
| F3 | `lib/parksystem/src/kasse.cpp` | 72–75, 94–97 | Duplizierter Code | `zahlen()` und `setzeEinfahrtszeit()` beginnen beide mit „normalisieren → suchen → schon bezahlt?“ (je 4 identische Zeilen). | Gemeinsame Methode `findeUnbezahlt(eingabeKz, &fahrzeug)`, die das `KassenErgebnis` liefert. | H | ✅ |
| F4 | `lib/parksystem/src/kasse.cpp` | 77–78 | Magic Strings / Lesbarkeit | Zahlart-Prüfung als verschachtelter Ausdruck mit `strcmp` und Kommentar „AK 3.2“. | Funktion `istGueltigeZahlart(art)` mit Konstanten `ZAHLART_KREDITKARTE`, `ZAHLART_TWINT`. | M | ✅ |
| F5 | `lib/parksystem/src/kasse.cpp` | 99 | Magic Number | `minutenZurueck * 60` | `SEKUNDEN_PRO_MINUTE` aus `parameter.h` (siehe F1). | N | ✅ |
| F6 | `lib/parksystem/src/schranke.cpp` | 42–90 | Lange Funktion / Verschachtelung | `verarbeite()` macht drei Dinge: Kennzeichen prüfen, Einfahrt behandeln, Ausfahrt behandeln. Zwei grosse `switch` in einem `if`, ~50 Zeilen. | Aufteilen in `verarbeiteEinfahrt(kz, manuell)` und `verarbeiteAusfahrt(kz)`; `verarbeite()` entscheidet nur noch. | H | ✅ |
| F7 | `lib/parksystem/src/schranke.cpp` / `.h` | 15, 38, 46–123; h:46, 62 | Magic Strings | Meldungstyp als String `"info"`, `"ok"`, `"fehler"` an 14 Stellen – Tippfehler würden nicht auffallen. | Konstanten `TYP_INFO`, `TYP_OK`, `TYP_FEHLER`. | H | ✅ |
| F8 | `lib/parksystem/src/schranke.cpp` | 31, 35, 93, 100, 105, 106, 118 | Magic Strings / Uneinheitlich | Ein Teil der Display-Texte ist als `MELDUNG_…` definiert, andere stehen direkt im Code („Bitte vorfahren“, „Willkommen – bitte vorfahren“, „Personal wurde benachrichtigt …“ usw.). | Alle festen Texte als `MELDUNG_…` in `schranke.h` sammeln. | M | ✅ |
| F9 | `lib/parksystem/src/schranke.cpp` | 15, 111, 117, 123 | Duplizierter Code | `melde(Zustand::BEREIT, "", "info")` kommt 4× vor. | Methode `zuruecksetzen()` („Grundstellung: zu, bereit“). | M | ✅ |
| F10 | `src/main.cpp` | 31, 96–97 | Namen / Magic Index | Das Array der Schranken heisst `seiten`, der Zugriff erfolgt über `seiten[0]` / `seiten[1]` – man muss wissen, dass 0 = Einfahrt ist. | Umbenennen in `schranken`, Referenzen `schrankeEin` / `schrankeAus` für den direkten Zugriff. | H | ✅ |
| F11 | `src/main.cpp` | 50–51, 66, 72–73, 120–121 | Duplizierter Code | JSON wird von Hand zusammengesetzt; Escaping (`replace("\"", "'")`) und `? "true" : "false"` sind mehrfach kopiert. | Hilfsfunktionen `jsonText()` und `jsonBool()`. | M | ✅ |
| F12 | `src/main.cpp` | 105–127 | Namen | In `handleFahrzeuge()` heisst der JSON-String `s` – sonst steht `s` überall für eine `Schranke`. Ebenso `j` / `t`. | Einheitlich `json` bzw. `text`. | N | ✅ |
| F13 | `src/main.cpp` | 152–180 | Lange Funktion | `setup()` initialisiert Serial, Servos, WLAN **und** registriert 12 Web-Routen. | `registriereRouten()` und `starteWlan()` auslagern. | M | ✅ |
| F14 | `src/main.cpp` / `platformio.ini` | 153 / 13 | Magic Number | Baudrate `115200` steht doppelt (Code und `monitor_speed`). | Konstante `SERIAL_BAUDRATE` in `config.h` (in `platformio.ini` bleibt der Wert, mit Hinweis). | N | ✅ |
| F15 | `src/hardware.h` | 32, 35 | Magic Numbers | `1700000000UL` und `3` ohne Erklärung. | `MIN_GUELTIGE_UNIXZEIT` („Nov. 2023, ältere Werte sind sicher falsch“) und `MAX_ABWEICHUNG_S`. | M | ✅ |
| F16 | `lib/parksystem/src/schranke.h` | 22 | Namen / Boolean-Parameter | Konstruktor `Schranke("ein", true, …)` – beim Lesen ist nicht klar, was `true` bedeutet. | `enum class Richtung { EINFAHRT, AUSFAHRT }`. | M | ❌ |
| F17 | `lib/parksystem/src/kasse.h` / `kennzeichen.h` | diverse | Namen | Abkürzung `kz` für Kennzeichen überall (Feld, Parameter, JSON). | Ausschreiben (`kennzeichen`). | N | ❌ |
| F18 | `lib/parksystem/src/kasse.cpp` | 34–36 | Design | `findeVeraenderbar()` nutzt `const_cast` auf das Ergebnis von `finde()`. | Suche in einer privaten Index-Funktion, `finde()` und `findeVeraenderbar()` bauen darauf auf. | N | ❌ |
| F19 | `lib/parksystem/src/parameter.h` / `kennzeichen.h` | – | Uneinheitlich | Konstanten teils als `#define`, teils als `static const`. | Einheitlich `constexpr`. | N | ❌ |
| F20 | alle | – | Kommentare | Kommentare wie `// AK 4.1`, `// TF-15` erklären nicht den Code, sondern verweisen auf Anforderungen / Testfälle. | Behalten: Rückverfolgbarkeit Anforderung → Code → Test ist gewollt. | – | ❌ (bewusst) |
| F21 | alle | – | Toter Code | Gesucht nach auskommentiertem / unbenutztem Code. | Nichts gefunden (wurde schon beim Refactoring „Test Doubles“ entfernt). | – | – |
| F22 | alle | – | Logik / Hardware | Vermischung von Gebührenberechnung und Hardware. | Bereits gelöst: Logik in `lib/parksystem`, Hardware nur in `src/hardware.h` (Dependency Injection). | – | – |

## Nicht umgesetzt – wieso?

- **F16 (Richtung statt `bool`)**: Sinnvoll, ändert aber die öffentliche Schnittstelle von `Schranke` und damit alle Testdateien. Wir wollten die Tests während des Refactorings **unverändert** lassen, damit sie als Regressionstest zählen. Kandidat für den nächsten Schritt.
- **F17 (`kz` ausschreiben)**: `kz` ist ein im Team und in der Weboberfläche/JSON (`?kz=…`, `"kz":`) etabliertes Kürzel. Umbenennen würde Web-API und Tests betreffen – viel Änderung für wenig Gewinn.
- **F18 (`const_cast`)**: Funktioniert korrekt, ist auf 1 Zeile beschränkt und privat. Niedrige Priorität.
- **F19 (`#define` → `constexpr`)**: Die Konstanten werden auch in `platformio`-Tests und Präprozessor-Kontext benutzt; reiner Stil, keine Verbesserung des Verhaltens. Niedrige Priorität.
- **F20 (Kommentare)**: Bewusst behalten (Rückverfolgbarkeit zum Testkonzept).

## Regressionstest

Nach **jedem** Refactoring-Commit:

```
pio test -e native     # 50 automatisierte Testfälle aus dem Testkonzept (TF-01 … TF-22)
pio run  -e pico       # Firmware baut weiterhin
```

Die Testdateien unter `test/` wurden im Branch `refactoring` **nicht verändert** – sie beweisen, dass sich das Verhalten nicht geändert hat.

## Reflexion (für die Präsentation)

**Vorher / Nachher 1 – Gebührenberechnung (F1, F2)**

```cpp
// vorher
uint32_t minuten = parkdauerSekunden / 60;
if (minuten == 0) minuten = 1;
uint32_t tage = minuten / 1440;
uint32_t rest = minuten % 1440;
uint32_t stunden = (rest + 59) / 60;
uint32_t restBetrag = stunden * TARIF_PRO_STUNDE;
if (restBetrag > TARIF_MAX_PRO_TAG) restBetrag = TARIF_MAX_PRO_TAG;
return tage * TARIF_MAX_PRO_TAG + restBetrag;

// nachher
uint32_t minuten = parkdauerSekunden / SEKUNDEN_PRO_MINUTE;
if (minuten == 0) minuten = 1;                       // erste Minute zaehlt bereits

uint32_t ganzeTage         = minuten / MINUTEN_PRO_TAG;
uint32_t minutenLetzterTag = minuten % MINUTEN_PRO_TAG;

uint32_t betragLetzterTag = angefangeneStunden(minutenLetzterTag) * TARIF_PRO_STUNDE;
if (betragLetzterTag > TARIF_MAX_PRO_TAG) betragLetzterTag = TARIF_MAX_PRO_TAG;

return ganzeTage * TARIF_MAX_PRO_TAG + betragLetzterTag;
```

**Vorher / Nachher 2 – `Schranke::verarbeite()` (F6, F7)**

Vorher eine ~50-zeilige Funktion mit `if (einfahrt_) { switch … } switch …` und `"fehler"`-Strings.
Nachher:

```cpp
bool Schranke::verarbeite(const char* eingabe, bool manuell) {
  char kz[KZ_LAENGE];
  if (!normalisiereKennzeichen(eingabe, kz, sizeof(kz))) {
    if (!manuell) melde(Zustand::NICHT_ERKANNT, MELDUNG_NICHT_ERKANNT, TYP_FEHLER);
    return false;
  }
  strncpy(kz_, kz, sizeof(kz_) - 1);
  if (einfahrt_) verarbeiteEinfahrt(kz, manuell);
  else           verarbeiteAusfahrt(kz);
  return true;
}
```

**Was hat das Refactoring erleichtert?**
- Die automatisierten Tests aus der Aufgabe „Test Doubles“ (50 Testfälle, laufen in ~15 s auf dem PC). Jeder Schritt konnte sofort geprüft werden – ohne Pico, Servos und WLAN.
- Die Trennung Logik / Hardware war schon gemacht. Dadurch war fast der ganze Code ohne Hardware testbar.

**Was hat es erschwert?**
- `src/main.cpp` und `src/hardware.h` (Webserver, Servo, WLAN) sind **nicht** automatisiert getestet. Dort konnten wir nur prüfen, dass die Firmware baut, und mussten manuell auf dem Pico testen (Webseite: Einfahrt, Zahlung, Ausfahrt).
- Die Web-API (JSON-Felder, Parameternamen wie `kz`) ist eine Schnittstelle zur Webseite – Umbenennungen dort hätten auch `webseite.h` betroffen. Deshalb haben wir F17 nicht umgesetzt.
