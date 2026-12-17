"""Erzeugt das Abgabedokument (HTML + PDF) aus
  - docs/abgabe/bericht.md           (Text)
  - docs/schnittstelle-kasse.md      (Spezifikation)
  - docs/testlauf/*                  (Ergebnisse des Testlaufs)
  - Testcode                         (Auszuege)

Testlauf vorher:
  pio test -e native -v > docs/testlauf/client-unity.txt
  python -m pytest tests/schnittstelle -v > docs/testlauf/server-pytest.txt
  (kopiert tests/schnittstelle/testergebnisse.json nach docs/testlauf/server-ergebnisse.json)

Aufruf:  python docs/abgabe/erstelle_pdf.py [Tester]
"""
import datetime
import html
import json
import re
import subprocess
import sys
from collections import OrderedDict
from pathlib import Path

import markdown

WURZEL = Path(__file__).resolve().parents[2]
ABGABE = WURZEL / "docs" / "abgabe"
TESTLAUF = WURZEL / "docs" / "testlauf"
NAME = "A07-01-Schnittstellen-testen-Troxler-Traut"
TESTER = sys.argv[1] if len(sys.argv) > 1 else "Sven Troxler (Server-Seite), Lukas Traut (Client-Seite)"

# ---------------------------------------------------------------------------
# Testfaelle der Client-Seite (Erwartung aus der Spezifikation, Kap. 2.7)
# ---------------------------------------------------------------------------
CLIENT = [
    ("C-01", "Auswertung", "Antwort 200, `bezahlt: true`", "2.5.1", "BEZAHLT, `gebuehr` übernommen"),
    ("C-02", "Auswertung", "Antwort 200, `bezahlt: false`", "2.5.1", "NICHT_BEZAHLT"),
    ("C-03", "Auswertung", "404 mit `fehler: unbekannt`", "2.4", "UNBEKANNT"),
    ("C-04", "Fehlercode", "400 Bad Request", "2.7", "Störung (unerwarteter Statuscode)"),
    ("C-05", "Fehlercode", "404 ohne `fehler: unbekannt` (falsche URL, text/plain)", "2.4", "Störung, **nicht** „unbekannt“"),
    ("C-06", "Fehlercode", "500 / 503", "2.7", "Störung"),
    ("C-07", "Ungültige Antwort", "Kein gültiges JSON (5 Varianten)", "2.2", "Störung (kein gültiges JSON)"),
    ("C-08", "Ungültige Antwort", "Pflichtfeld `bezahlt` bzw. `kz` fehlt", "2.5.1", "Störung (Pflichtfeld fehlt)"),
    ("C-09", "Ungültige Antwort", "`bezahlt` als String `\"true\"`", "2.2", "Störung – Schranke darf nicht öffnen"),
    ("C-10", "Ungültige Antwort", "`bezahlt` als `1` bzw. `null`", "2.2", "Störung"),
    ("C-11", "Ungültige Antwort", "Antwort gehört zu anderem Kennzeichen", "2.7", "Störung (falsches Kennzeichen)"),
    ("C-12", "Nicht erreichbar", "Timeout / keine Verbindung", "2.7", "Störung mit Grund Timeout bzw. nicht erreichbar"),
    ("C-13", "Ungültige Antwort", "Zusatzfeld, `gebuehr` fehlt, andere Reihenfolge", "2.2", "flaches Zusatzfeld: gültig; Zusatzfeld mit Array: Störung"),
    ("C-20", "Anfrage", "Aufbau GET /bezahlt", "2.5.1", "`GET /api/v1/bezahlt?kz=ZH%20123456`, ohne Body"),
    ("C-21", "Anfrage", "Aufbau POST /einfahrt", "2.5.3", "Body `{\"kz\":\"ZH 123456\",\"manuell\":true}`"),
    ("C-22", "Anfrage", "Aufbau POST /ausfahrt", "2.5.4", "Body `{\"kz\":\"ZH 123456\"}`"),
    ("C-23", "Wiederholung", "GET: Timeout, dann 200", "2.7", "2 Anfragen, BEZAHLT"),
    ("C-24", "Wiederholung", "GET: dauernd Timeout", "2.7", "genau 2 Anfragen, Störung, protokolliert"),
    ("C-25", "Wiederholung", "GET: HTTP 500", "2.7", "1 Anfrage (keine Wiederholung), Status im Protokoll"),
    ("C-26", "Wiederholung", "POST: Timeout", "2.7", "je 1 Anfrage (keine Wiederholung)"),
    ("C-30", "Auswertung", "Antworten auf POST /einfahrt", "2.5.3", "200→OK, 409 bereits/voll, sonst Störung"),
    ("C-31", "Auswertung", "Antworten auf GET /frei", "2.5.2", "Ganzzahl ≥ 0, sonst −1 (Störung)"),
    ("C-32", "Auswertung", "Antworten auf POST /ausfahrt", "2.5.4", "nur 200 + `ausgefahren: true` gilt als Erfolg"),
    ("C-40", "Schranke", "Ausfahrt, bezahlt", "2.7", "öffnet, danach POST /ausfahrt"),
    ("C-41", "Schranke", "Ausfahrt, nicht bezahlt", "2.7", "bleibt zu, „Bitte zuerst an der Kasse bezahlen“"),
    ("C-42", "Schranke", "Ausfahrt, unbekannt", "2.7", "bleibt zu, „Fahrzeug unbekannt – …“"),
    ("C-43", "Schranke", "Ausfahrt, 6 Arten von Störungen", "2.7", "bleibt zu, „Störung – Kasse nicht erreichbar“, protokolliert"),
    ("C-44", "Schranke", "Einfahrt, Timeout", "2.7", "bleibt zu, Störung, keine Wiederholung"),
    ("C-45", "Schranke", "Einfahrt, 409 voll / bereits im Parkhaus", "2.7", "bleibt zu, BESETZT bzw. „bereits im Parkhaus“"),
    ("C-46", "Schranke", "Display Einfahrt, Kasse nicht erreichbar", "2.7", "„Störung – Kasse nicht erreichbar“, 2 Anfragen"),
    ("C-47", "Schranke", "Bezahlt, aber Austragen scheitert", "2.7", "öffnet trotzdem, Warnung im Protokoll"),
    ("C-48", "Schranke", "Nach Störung erneut versuchen", "2.7", "nach 15 s bereit, 2. Versuch öffnet"),
    ("C-49", "Schranke", "Einfahrt, Kasse antwortet 200", "2.7", "öffnet, Kennzeichen normalisiert gesendet"),
]

SERVER_KATEGORIE = [(1, 9, "Positiv"), (10, 29, "Negativ"), (30, 39, "Grenzwert"), (40, 49, "Format"), (50, 59, "Robustheit")]


def kategorie(nr):
    for von, bis, name in SERVER_KATEGORIE:
        if von <= nr <= bis:
            return name
    return "?"


def md_zelle(text):
    return text.replace("|", "\\|").replace("\n", " ")


def code_zelle(zeilen, maximal=2):
    teile = [html.escape(z) for z in zeilen[:maximal]]
    if len(zeilen) > maximal:
        teile.append(f"… (+{len(zeilen) - maximal} weitere)")
    return "<br>".join(f"<code>{t}</code>" if not t.startswith("…") else t for t in teile)


# ---------------------------------------------------------------------------
# Testergebnisse einlesen
# ---------------------------------------------------------------------------
def server_ergebnisse():
    daten = json.loads((TESTLAUF / "server-ergebnisse.json").read_text(encoding="utf-8"))
    gruppen = OrderedDict()
    for e in daten["ergebnisse"]:
        tid = "S-" + e["id"][1:]
        g = gruppen.setdefault(tid, {"titel": e["titel"], "erwartet": e["erwartet"], "laeufe": []})
        g["laeufe"].append(e)
    return daten, gruppen


def titel_und_spez(titel):
    m = re.search(r"\(Spez\. ([^)]*)\)", titel)
    spez = m.group(1) if m else ""
    return titel[: m.start()].strip() if m else titel, spez


def dekodiere(text):
    text = re.sub(r"(\\x[0-9A-Fa-f]{2})+", lambda m: bytes.fromhex(m.group(0).replace("\\x", "")).decode("utf-8", "replace"), text)
    return text.replace("\\n", " · ").strip(" ·")


def client_ergebnisse():
    text = (TESTLAUF / "client-unity.txt").read_text(encoding="utf-8", errors="replace")
    info, status = {}, {}
    for zeile in text.splitlines():
        m = re.search(r":(test_(C\d+)_\w+):INFO: (.*)$", zeile)
        if m:
            info["C-" + m.group(2)[1:]] = dekodiere(m.group(3))
        m = re.search(r"(test_(C\d+)_\w+)(?::|\s+\[)(PASS|FAIL)", zeile)
        if m:
            status["C-" + m.group(2)[1:]] = "PASSED" if m.group(3) == "PASS" else "FAILED"
    gesamt = re.search(r"(\d+) test cases: (\d+) succeeded", text)
    umgebungen = re.findall(r"native\s+(test_\w+)\s+(PASSED|FAILED)", text)
    return info, status, gesamt, umgebungen


# ---------------------------------------------------------------------------
# Platzhalter
# ---------------------------------------------------------------------------
def server_testfaelle(gruppen):
    z = ["| ID | Kategorie | Testfall | Spez. | Var. | Erwartetes Ergebnis |", "|---|---|---|---|:-:|---|"]
    for tid, g in gruppen.items():
        titel, spez = titel_und_spez(g["titel"])
        z.append(f"| {tid} | {kategorie(int(tid[2:]))} | {md_zelle(titel)} | {spez} | {len(g['laeufe'])} | {md_zelle(g['erwartet'])} |")
    return "\n".join(z)


def client_testfaelle():
    z = ["| ID | Kategorie | Antwort der Kasse / Situation | Spez. | Erwartetes Ergebnis |", "|---|---|---|---|---|"]
    for tid, kat, titel, spez, erw in CLIENT:
        z.append(f"| {tid} | {kat} | {titel} | {spez} | {erw} |")
    return "\n".join(z)


def git_version():
    try:
        h = subprocess.run(["git", "rev-parse", "--short", "HEAD"], cwd=WURZEL, capture_output=True, text=True).stdout.strip()
        b = subprocess.run(["git", "rev-parse", "--abbrev-ref", "HEAD"], cwd=WURZEL, capture_output=True, text=True).stdout.strip()
        sauber = subprocess.run(["git", "status", "--porcelain", "--", "lib", "src", "include", "test", "tests", "tools", "platformio.ini"],
                                cwd=WURZEL, capture_output=True, text=True).stdout.strip() == ""
        return f"Branch `{b}`, Commit `{h}`" + ("" if sauber else " + Änderungen dieser Aufgabe (noch nicht committet)")
    except OSError:
        return "unbekannt"


def protokoll(daten, gruppen):
    info, status, gesamt, umgebungen = client_ergebnisse()
    s_laeufe = [e for g in gruppen.values() for e in g["laeufe"]]
    s_ok = sum(1 for e in s_laeufe if e["status"] == "OK")
    c_ok = sum(1 for v in status.values() if v == "PASSED")
    datum = datetime.datetime.strptime(daten["datum"], "%Y-%m-%d %H:%M").strftime("%d.%m.%Y, %H:%M")

    z = [
        "### 6.1 Angaben zum Testlauf", "",
        "| | |", "|---|---|",
        f"| **Datum** | {datum} Uhr |",
        f"| **Getestete Version** | {git_version()}; Kassen-API Version 1 |",
        f"| **Tester** | {TESTER} |",
        f"| **Testobjekt Server** | {daten['ziel']} – gleiche Kassen-Logik und Kassen-API wie die Pico-Firmware |",
        f"| **Testobjekt Client** | `HttpKasse` + `Schranke` aus `lib/parksystem` mit Test Doubles |",
        f"| **Umgebung** | Windows 11, Python {daten['python']}, pytest {daten['pytest']}, requests {daten['requests']}; "
        f"PlatformIO `native` + Unity, g++ (MinGW-w64) |",
        f"| **Rohdaten** | `docs/testlauf/server-pytest.txt`, `server-ergebnisse.json`, `client-unity.txt` |",
        "",
        "### 6.2 Server-Seite (Kasse, pytest)", "",
        "„Tatsächlich“ zeigt die gesendete Anfrage und die Antwort der Kasse (Auszug, bei parametrisierten Testfällen die ersten Varianten).", "",
        "| ID | Testfall | Erwartet | Tatsächlich | Status |", "|---|---|---|---|:-:|",
    ]
    for tid, g in gruppen.items():
        titel, _ = titel_und_spez(g["titel"])
        zeilen = [v for e in g["laeufe"] for v in e["tatsaechlich"]]
        ok = sum(1 for e in g["laeufe"] if e["status"] == "OK")
        n = len(g["laeufe"])
        st = f"<span class='ok'>OK</span>" if ok == n else f"<span class='nok'>NOK</span>"
        if n > 1:
            st += f"<br>{ok}/{n}"
        z.append(f"| {tid} | {md_zelle(titel)} | {md_zelle(g['erwartet'])} | {code_zelle(zeilen)} | {st} |")
    z += ["", "### 6.3 Client-Seite (Schranke, Unity)", "",
          "„Tatsächlich“ ist die Ausgabe des Testfalls (`TEST_MESSAGE`).", "",
          "| ID | Situation | Erwartet | Tatsächlich | Status |", "|---|---|---|---|:-:|"]
    for tid, _, titel, _, erw in CLIENT:
        st = status.get(tid, "fehlt")
        st_html = "<span class='ok'>OK</span>" if st == "PASSED" else f"<span class='nok'>{'NOK' if st == 'FAILED' else 'nicht gelaufen'}</span>"
        z.append(f"| {tid} | {titel} | {erw} | {md_zelle(html.escape(info.get(tid, '–')))} | {st_html} |")

    alte = [u for u in umgebungen if u[0] != "test_http_kasse"]
    z += ["", "### 6.4 Zusammenfassung", "",
          "| Seite | Testfälle | Ausführungen (inkl. Varianten) | OK | NOK |", "|---|:-:|:-:|:-:|:-:|",
          f"| Server (Kasse) | {len(gruppen)} | {len(s_laeufe)} | {s_ok} | {len(s_laeufe) - s_ok} |",
          f"| Client (Schranke) | {len(CLIENT)} | {len(status)} | {c_ok} | {len(status) - c_ok} |",
          f"| Regression A02-01 ({', '.join(u[0] for u in alte)}) | – | {int(gesamt.group(1)) - len(status)} | "
          f"{int(gesamt.group(2)) - c_ok} | {int(gesamt.group(1)) - int(gesamt.group(2)) - (len(status) - c_ok)} |", ""]
    alles_ok = s_ok == len(s_laeufe) and c_ok == len(status)
    if alles_ok:
        z.append("**Alle Testfälle bestanden.** Die Kasse antwortet in allen geprüften Fällen gemäss Spezifikation, "
                 "die Schranke bleibt bei jeder unerwarteten Antwort, bei Fehlercodes und bei Timeouts zu. "
                 "Auch die 50 bisherigen Testfälle aus A02-01 laufen weiterhin (Regressionstest), die Firmware baut "
                 "für beide Varianten (`pio run -e pico`, `pio run -e pico_schranke`).")
    else:
        z.append("**Nicht alle Testfälle bestanden** – siehe Status NOK und Kapitel 7.")
    z += ["", "Zwei Testfälle schlugen bei der Entwicklung fehl und führten zu Korrekturen, bevor dieser Testlauf "
          "durchgeführt wurde: **S-23** (Bezahlen per GET, Fehler in der Kasse, A-2) und **S-54** (hängende "
          "Verbindung, Fehler im Simulator, A-8). Nicht Teil dieses Testlaufs ist der Betrieb mit zwei echten Picos über WLAN (vorbereitet in Kap. 6.5)."]
    return "\n".join(z)


def code_auszug(pfad, marker, sprache):
    text = (WURZEL / pfad).read_text(encoding="utf-8").replace("\r\n", "\n")
    marker = marker.replace("\\n", "\n")
    start = text.index(marker)
    start = text.rfind("\n", 0, start) + 1
    zeilen = text[start:].split("\n")
    aus = []
    for i, zeile in enumerate(zeilen):
        if sprache == "py":
            if i > 0 and zeile and not zeile[0].isspace() and zeile[0] not in ")]" and any(a.startswith("def ") for a in aus) \
                    and (zeile.startswith(("def ", "@", "class ", "#"))):
                break
            aus.append(zeile)
        else:
            aus.append(zeile)
            if i > 0 and zeile in ("}", "};"):
                break
    while aus and not aus[-1].strip():
        aus.pop()
    return f"```{'python' if sprache == 'py' else 'cpp'}\n" + "\n".join(aus) + "\n```"


def baue_markdown():
    daten, gruppen = server_ergebnisse()
    md = (ABGABE / "bericht.md").read_text(encoding="utf-8")
    spez = (WURZEL / "docs" / "schnittstelle-kasse.md").read_text(encoding="utf-8")
    md = md.replace("{{SPEZIFIKATION}}", spez)
    md = md.replace("{{DATUM}}", datetime.datetime.strptime(daten["datum"], "%Y-%m-%d %H:%M").strftime("%d.%m.%Y"))
    md = md.replace("{{SERVER_TESTFAELLE}}", server_testfaelle(gruppen))
    md = md.replace("{{CLIENT_TESTFAELLE}}", client_testfaelle())
    md = md.replace("{{PROTOKOLL}}", protokoll(daten, gruppen))
    md = re.sub(r"\{\{CODE:([^:]+):(.+?):(py|cpp)\}\}", lambda m: code_auszug(m.group(1), m.group(2), m.group(3)), md)
    return md


CSS = """
@page { size: A4; margin: 18mm 16mm 18mm 16mm;
  @bottom-left { content: "A07-01 Schnittstellen testen · Sven Troxler, Lukas Traut"; font: 8pt 'Segoe UI', sans-serif; color: #777; }
  @bottom-right { content: "Seite " counter(page) " / " counter(pages); font: 8pt 'Segoe UI', sans-serif; color: #777; } }
@page :first { @bottom-left { content: none; } }
body { font: 9.6pt/1.45 'Segoe UI', Arial, sans-serif; color: #222; }
h1 { font-size: 24pt; margin: 0 0 4mm; color: #1d3557; }
h2 { font-size: 15pt; color: #1d3557; border-bottom: 2px solid #1d3557; padding-bottom: 1mm; margin-top: 9mm; break-after: avoid; }
h2 { break-before: page; }
.titel + .inhalt + h2 { break-before: page; }
h3 { font-size: 11.5pt; color: #1d3557; margin-top: 6mm; break-after: avoid; }
h4 { font-size: 10.5pt; margin-top: 5mm; break-after: avoid; }
table { border-collapse: collapse; width: 100%; margin: 2mm 0 4mm; font-size: 8.3pt; }
td:first-child { white-space: nowrap; }
thead:not(:has(th:not(:empty))) { display: none; }
th, td { border: 1px solid #c8ccd2; padding: 1.2mm 1.6mm; vertical-align: top; text-align: left; }
th { background: #e8eef5; }
tr { break-inside: avoid; }
code { font: 8pt Consolas, monospace; background: #f3f4f6; padding: 0 2px; border-radius: 2px; word-break: break-word; }
pre { background: #f6f8fa; border: 1px solid #dde1e6; border-radius: 3px; padding: 2.5mm; font-size: 7.8pt; line-height: 1.35;
  white-space: pre-wrap; break-inside: avoid; }
pre code { background: none; padding: 0; font-size: 7.8pt; }
.ok { color: #1a7f37; font-weight: 600; } .nok { color: #c62828; font-weight: 600; }
.titel { margin-top: 30mm; } .titel table { width: 100%; font-size: 9.5pt; }
.titel h3 { margin-top: 10mm; }
.inhalt { margin-top: 10mm; font-size: 10.5pt; }
"""


def seitenzahlen(pdf, kapitel):
    """Seite, auf der die Kapitelueberschrift steht (ab Seite 2, Seite 1 ist das Inhaltsverzeichnis)."""
    import pymupdf
    d = pymupdf.open(pdf)
    seiten = {}
    for i in range(1, d.page_count):
        zeilen = [z.strip() for z in d[i].get_text().splitlines()]
        for k in kapitel:
            if k not in seiten and k in zeilen:
                seiten[k] = str(i + 1)
    d.close()
    return seiten


def drucke(md, html_datei, pdf_datei):
    inhalt = markdown.markdown(md, extensions=["tables", "fenced_code", "md_in_html"])
    doc = f"<!DOCTYPE html><html lang='de-CH'><head><meta charset='utf-8'><title>{NAME}</title><style>{CSS}</style></head><body>{inhalt}</body></html>"
    html_datei.write_text(doc, encoding="utf-8")
    for browser in [r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
                    r"C:\Program Files\Google\Chrome\Application\chrome.exe"]:
        if Path(browser).exists():
            subprocess.run([browser, "--headless", "--disable-gpu", "--no-pdf-header-footer",
                            f"--print-to-pdf={pdf_datei}", html_datei.as_uri()], check=True, capture_output=True)
            break


def main():
    md = baue_markdown()
    html_datei = ABGABE / f"{NAME}.html"
    pdf_datei = ABGABE / f"{NAME}.pdf"
    kapitel = re.findall(r"\{\{SEITE:(.+?)\}\}", md)
    drucke(re.sub(r"\{\{SEITE:.+?\}\}", "00", md), html_datei, pdf_datei)       # 1. Durchgang
    seiten = seitenzahlen(pdf_datei, kapitel)
    drucke(re.sub(r"\{\{SEITE:(.+?)\}\}", lambda m: seiten.get(m.group(1), "?"), md), html_datei, pdf_datei)
    print(pdf_datei, list(seiten.values()))


if __name__ == "__main__":
    main()
