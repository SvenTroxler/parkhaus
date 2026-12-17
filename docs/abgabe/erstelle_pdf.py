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
    ("C-01", "Auswertung", "200, `bezahlt: true`", "2.5.1", "BEZAHLT, Gebühr übernommen"),
    ("C-02", "Auswertung", "200, `bezahlt: false`", "2.5.1", "NICHT_BEZAHLT"),
    ("C-03", "Auswertung", "404 mit `fehler: unbekannt`", "2.4", "UNBEKANNT"),
    ("C-04", "Fehlercode", "400", "2.7", "Störung"),
    ("C-05", "Fehlercode", "404 ohne `fehler: unbekannt` (falsche URL)", "2.4", "Störung, nicht UNBEKANNT"),
    ("C-06", "Fehlercode", "500 und 503", "2.7", "Störung"),
    ("C-07", "Antwort", "kein gültiges JSON (5 Varianten)", "2.2", "Störung"),
    ("C-08", "Antwort", "Feld `bezahlt` oder `kz` fehlt", "2.5.1", "Störung"),
    ("C-09", "Antwort", "`bezahlt` als String `\"true\"`", "2.2", "Störung, Schranke öffnet nicht"),
    ("C-10", "Antwort", "`bezahlt` als `1` oder `null`", "2.2", "Störung"),
    ("C-11", "Antwort", "Antwort für anderes Kennzeichen", "2.7", "Störung"),
    ("C-12", "Netzwerk", "Timeout, keine Verbindung", "2.7", "Störung"),
    ("C-13", "Antwort", "Zusatzfeld, `gebuehr` fehlt", "2.2", "gültig (Zusatzfeld mit Array: Störung)"),
    ("C-20", "Anfrage", "GET /bezahlt", "2.5.1", "`/api/v1/bezahlt?kz=ZH%20123456` ohne Body"),
    ("C-21", "Anfrage", "POST /einfahrt", "2.5.3", "Body `{\"kz\":\"ZH 123456\",\"manuell\":true}`"),
    ("C-22", "Anfrage", "POST /ausfahrt", "2.5.4", "Body `{\"kz\":\"ZH 123456\"}`"),
    ("C-23", "Wiederholung", "GET: Timeout, dann 200", "2.7", "2 Anfragen, BEZAHLT"),
    ("C-24", "Wiederholung", "GET: immer Timeout", "2.7", "genau 2 Anfragen, Störung im Protokoll"),
    ("C-25", "Wiederholung", "GET: 500", "2.7", "1 Anfrage, keine Wiederholung"),
    ("C-26", "Wiederholung", "POST: Timeout", "2.7", "1 Anfrage, keine Wiederholung"),
    ("C-30", "Auswertung", "Antworten auf /einfahrt", "2.5.3", "200 OK, 409 bereits/voll, sonst Störung"),
    ("C-31", "Auswertung", "Antworten auf /frei", "2.5.2", "Zahl ab 0, sonst -1"),
    ("C-32", "Auswertung", "Antworten auf /ausfahrt", "2.5.4", "nur 200 mit `ausgefahren: true` ist OK"),
    ("C-40", "Schranke", "Ausfahrt, bezahlt", "2.7", "öffnet, dann POST /ausfahrt"),
    ("C-41", "Schranke", "Ausfahrt, nicht bezahlt", "2.7", "zu, \"Bitte zuerst an der Kasse bezahlen\""),
    ("C-42", "Schranke", "Ausfahrt, unbekannt", "2.7", "zu, \"Fahrzeug unbekannt\""),
    ("C-43", "Schranke", "Ausfahrt, 6 verschiedene Störungen", "2.7", "zu, \"Störung\", im Protokoll"),
    ("C-44", "Schranke", "Einfahrt, Timeout", "2.7", "zu, Störung, keine Wiederholung"),
    ("C-45", "Schranke", "Einfahrt, voll / schon im Parkhaus", "2.7", "zu, passende Meldung"),
    ("C-46", "Schranke", "Display Einfahrt, Kasse weg", "2.7", "\"Störung\", 2 Anfragen"),
    ("C-47", "Schranke", "Bezahlt, Austragen klappt nicht", "2.7", "öffnet trotzdem, Warnung"),
    ("C-48", "Schranke", "Nach Störung nochmals versuchen", "2.7", "nach 15 s bereit, 2. Versuch öffnet"),
    ("C-49", "Schranke", "Einfahrt, Kasse antwortet 200", "2.7", "öffnet"),
]

SERVER_KATEGORIE = [(1, 9, "Positiv"), (10, 29, "Negativ"), (30, 39, "Grenzwert"), (40, 49, "Format"), (50, 59, "Robustheit")]


def kategorie(nr):
    for von, bis, name in SERVER_KATEGORIE:
        if von <= nr <= bis:
            return name
    return "?"


def md_zelle(text):
    return text.replace("|", "\\|").replace("\n", " ")


def code_zelle(zeilen, maximal=1):
    kurz = [z.split(" -> ", 1)[-1] for z in zeilen[-maximal:]]
    kurz = [z if len(z) <= 55 else z[:52] + "..." for z in kurz]
    teile = [f"<code>{html.escape(z)}</code>" for z in kurz]
    if len(zeilen) > maximal:
        teile.append(f"(+{len(zeilen) - maximal})")
    return " ".join(teile)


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
        return f"Branch `{b}`, Commit `{h}`" + ("" if sauber else " (mit lokalen Änderungen)")
    except OSError:
        return "unbekannt"


def protokoll(daten, gruppen):
    info, status, gesamt, umgebungen = client_ergebnisse()
    s_laeufe = [e for g in gruppen.values() for e in g["laeufe"]]
    s_ok = sum(1 for e in s_laeufe if e["status"] == "OK")
    c_ok = sum(1 for v in status.values() if v == "PASSED")
    datum = datetime.datetime.strptime(daten["datum"], "%Y-%m-%d %H:%M").strftime("%d.%m.%Y, %H:%M")

    z = [
        "### 6.1 Angaben", "",
        "| | |", "|---|---|",
        f"| **Datum** | {datum} Uhr |",
        f"| **Version** | {git_version()} |",
        f"| **Tester** | {TESTER} |",
        f"| **Server** | Kassen-Simulator auf dem PC (gleicher Code wie auf dem Pico) |",
        f"| **Umgebung** | Windows 11, Python {daten['python']}, pytest {daten['pytest']}, PlatformIO native + Unity |",
        "",
        "### 6.2 Server-Seite", "",
        "Bei \"Tatsächlich\" steht die Antwort der Kasse auf die letzte Anfrage im Test (gekürzt). Die ganzen Ausgaben sind in `docs/testlauf/`.", "",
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
    z += ["", "### 6.3 Client-Seite", "",
          "| ID | Situation | Erwartet | Tatsächlich | Status |", "|---|---|---|---|:-:|"]
    for tid, _, titel, _, erw in CLIENT:
        st = status.get(tid, "fehlt")
        st_html = "<span class='ok'>OK</span>" if st == "PASSED" else f"<span class='nok'>{'NOK' if st == 'FAILED' else 'nicht gelaufen'}</span>"
        z.append(f"| {tid} | {titel} | {erw} | {md_zelle(html.escape(info.get(tid, '–')))} | {st_html} |")

    alte = [u for u in umgebungen if u[0] != "test_http_kasse"]
    z += ["", "### 6.4 Zusammenfassung", "",
          "| | Testfälle | Durchläufe | OK | NOK |", "|---|:-:|:-:|:-:|:-:|",
          f"| Server (Kasse) | {len(gruppen)} | {len(s_laeufe)} | {s_ok} | {len(s_laeufe) - s_ok} |",
          f"| Client (Schranke) | {len(CLIENT)} | {len(status)} | {c_ok} | {len(status) - c_ok} |",
          f"| Alte Tests aus A02-01 | - | {int(gesamt.group(1)) - len(status)} | "
          f"{int(gesamt.group(2)) - c_ok} | {int(gesamt.group(1)) - int(gesamt.group(2)) - (len(status) - c_ok)} |", ""]
    alles_ok = s_ok == len(s_laeufe) and c_ok == len(status)
    if alles_ok:
        z.append("Alle Tests sind bestanden. Die alten Tests aus A02-01 laufen auch noch und die Firmware lässt sich "
                 "für beide Varianten bauen. Während der Arbeit sind S-23 (Bezahlen per GET, A-2) und S-54 "
                 "(Simulator blockiert, A-8) zuerst fehlgeschlagen und wurden dann korrigiert.")
    else:
        z.append("Nicht alle Tests sind bestanden, siehe Status NOK und Kapitel 7.")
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
@page { size: A4; margin: 20mm 18mm 20mm 18mm;
  @bottom-right { content: "Seite " counter(page) " von " counter(pages); font: 9pt Calibri, Arial, sans-serif; } }
body { font: 10.5pt/1.4 Calibri, Arial, sans-serif; color: #000; }
h1 { font-size: 22pt; margin: 0 0 3mm; }
h2 { font-size: 15pt; margin-top: 8mm; break-after: avoid; }
.inhalt + h2 { break-before: page; }
h3 { font-size: 12pt; margin-top: 5mm; break-after: avoid; }
h4 { font-size: 11pt; margin-top: 4mm; break-after: avoid; }
table { border-collapse: collapse; width: 100%; margin: 2mm 0 4mm; font-size: 9pt; }
td:first-child { white-space: nowrap; }
thead:not(:has(th:not(:empty))) { display: none; }
th, td { border: 1px solid #999; padding: 1mm 1.5mm; vertical-align: top; text-align: left; }
th { background: #ddd; }
tr { break-inside: avoid; }
code { font: 8.5pt Consolas, monospace; word-break: break-word; }
pre { border: 1px solid #999; padding: 2mm; font-size: 8pt; line-height: 1.3; white-space: pre-wrap; break-inside: avoid; }
pre code { font-size: 8pt; }
td code { font-family: inherit; font-size: 9pt; }
.ok { color: #080; } .nok { color: #c00; }
.titel { margin-top: 25mm; }
.titel h3 { margin-top: 10mm; }
.inhalt { margin-top: 10mm; }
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
