"""Black-Box-Tests der Kassen-Schnittstelle (Server-Seite), Spezifikation:
docs/schnittstelle-kasse.md. Die Kasse wird nur ueber HTTP angesprochen.

Ausfuehren:  python -m pytest tests/schnittstelle -v
             (KASSE_URL=http://192.168.42.1 fuer den echten Pico)

Namensschema: test_S<nr>_...  -> Testfall S-<nr> im Dokument
"""
import socket
import threading
import time
from urllib.parse import urlparse

import pytest

KZ = "ZH 123456"


def fehlercode(r):
    return r.json()["fehler"]


# ===========================================================================
# Positivtests
# ===========================================================================
def test_S01_eingefahren_nicht_bezahlt(api):
    """Eingefahren, nicht bezahlt (Spez. 2.5.1)
    Erwartet: 200, {"kz":"ZH 123456","bezahlt":false,"gebuehr":200}"""
    api.einfahren(KZ)
    r = api.get("/api/v1/bezahlt", params={"kz": KZ})
    assert r.status_code == 200
    assert r.json() == {"kz": KZ, "bezahlt": False, "gebuehr": 200}


def test_S02_eingefahren_und_bezahlt(api):
    """Eingefahren und bezahlt (Spez. 2.5.1)
    Erwartet: 200, bezahlt=true, gebuehr = bezahlter Betrag"""
    api.einfahren(KZ)
    betrag = api.bezahlen(KZ)
    r = api.get("/api/v1/bezahlt", params={"kz": KZ})
    assert r.status_code == 200
    assert r.json() == {"kz": KZ, "bezahlt": True, "gebuehr": betrag}


def test_S03_freie_plaetze(api):
    """Freie Plätze (Spez. 2.5.2)
    Erwartet: leer {"frei":3,"kapazitaet":3}, nach 1 Einfahrt frei=2"""
    assert api.get("/api/v1/frei").json() == {"frei": 3, "kapazitaet": 3}
    api.einfahren(KZ)
    assert api.get("/api/v1/frei").json() == {"frei": 2, "kapazitaet": 3}


def test_S04_einfahrt_ok(api):
    """Einfahrt melden (Spez. 2.5.3)
    Erwartet: 200, {"kz":"ZH 123456","manuell":false,"frei":2}"""
    r = api.post("/api/v1/einfahrt", json={"kz": "zh123456"})
    assert r.status_code == 200
    assert r.json() == {"kz": KZ, "manuell": False, "frei": 2}


def test_S05_einfahrt_manuell(api):
    """Einfahrt manuell erfasst (Spez. 2.5.3, AK 6.3)
    Erwartet: 200, manuell=true"""
    r = api.post("/api/v1/einfahrt", json={"kz": KZ, "manuell": True})
    assert r.status_code == 200
    assert r.json()["manuell"] is True


def test_S06_ausfahrt_bezahlt(api):
    """Ausfahrt nach Bezahlung (Spez. 2.5.4)
    Erwartet: 200 ausgefahren=true, danach ist das Fahrzeug unbekannt (404)"""
    api.einfahren(KZ)
    api.bezahlen(KZ)
    r = api.post("/api/v1/ausfahrt", json={"kz": KZ})
    assert r.status_code == 200
    assert r.json() == {"kz": KZ, "ausgefahren": True, "frei": 3}
    assert api.get("/api/v1/bezahlt", params={"kz": KZ}).status_code == 404


def test_S07_gebuehr_nach_61_minuten(api):
    """Gebühr wächst mit der Parkdauer (Spez. 2.5.1, Tarif)
    Erwartet: nach 61 min gebuehr=400 (2 angefangene Stunden)"""
    api.einfahren(KZ)
    api.post("/api/test/einfahrtszeit", params={"kz": KZ, "minuten": 61})
    assert api.get("/api/v1/bezahlt", params={"kz": KZ}).json()["gebuehr"] == 400


# ===========================================================================
# Negativtests
# ===========================================================================
def test_S10_unbekanntes_kennzeichen(api):
    """Unbekanntes Kennzeichen (Spez. 2.5.1)
    Erwartet: 404 {"fehler":"unbekannt",...}"""
    r = api.get("/api/v1/bezahlt", params={"kz": "LU 4711"})
    assert r.status_code == 404
    assert fehlercode(r) == "unbekannt"


def test_S11_parameter_fehlt(api):
    """Parameter kz fehlt (Spez. 2.5.1)
    Erwartet: 400 kz_fehlt"""
    r = api.get("/api/v1/bezahlt")
    assert r.status_code == 400
    assert fehlercode(r) == "kz_fehlt"


@pytest.mark.parametrize("kz", ["", "   "])
def test_S12_parameter_leer(api, kz):
    """Parameter kz leer oder nur Leerzeichen (Spez. 2.5.1)
    Erwartet: 400 kz_fehlt"""
    r = api.get("/api/v1/bezahlt", params={"kz": kz})
    assert r.status_code == 400
    assert fehlercode(r) == "kz_fehlt"


@pytest.mark.parametrize("kz", ["123456", "ZH", "ZH 0", "ZH 007"])
def test_S13_kennzeichen_ungueltig(api, kz):
    """Kennzeichen mit falschem Format (Spez. 2.3)
    Erwartet: 400 kz_ungueltig"""
    r = api.get("/api/v1/bezahlt", params={"kz": kz})
    assert r.status_code == 400
    assert fehlercode(r) == "kz_ungueltig"


@pytest.mark.parametrize("methode,pfad,erlaubt", [
    ("POST", "/api/v1/bezahlt?kz=ZH%20123456", "GET"),
    ("DELETE", "/api/v1/frei", "GET"),
    ("GET", "/api/v1/einfahrt", "POST"),
    ("PUT", "/api/v1/ausfahrt", "POST"),
])
def test_S14_falsche_methode(api, methode, pfad, erlaubt):
    """Falsche HTTP-Methode (Spez. 2.4)
    Erwartet: 405 {"fehler":"methode"} und Header Allow"""
    r = api.anfrage(methode, pfad)
    assert r.status_code == 405
    assert fehlercode(r) == "methode"
    assert r.headers.get("Allow") == erlaubt


def test_S15_unbekannte_url(api):
    """Unbekannte URL (Spez. 2.4)
    Erwartet: /api/v1/... -> 404 JSON nicht_gefunden; ausserhalb der API 404 text/plain"""
    r = api.get("/api/v1/gibtsnicht")
    assert r.status_code == 404
    assert fehlercode(r) == "nicht_gefunden"
    r = api.get("/api/bezahlt", params={"kz": KZ})
    assert r.status_code == 404
    assert r.headers["Content-Type"].startswith("text/plain")


@pytest.mark.parametrize("body", [
    "kein json",
    "",
    '{kz:"ZH 123456"}',
    '{"kz":"ZH 123456",}',
    '{"kz":"ZH 123456"',
    '["ZH 123456"]',
    '{"kz":{"nr":"ZH 123456"}}',
    '{"kz":"ZH 123456"} {}',
])
def test_S16_ungueltiges_json(api, body):
    """Ungültiges JSON im Request-Body (Spez. 2.5.3)
    Erwartet: 400 json_ungueltig, nichts gespeichert"""
    r = api.post("/api/v1/einfahrt", data=body, headers={"Content-Type": "application/json"})
    assert r.status_code == 400
    assert fehlercode(r) == "json_ungueltig"
    assert api.get("/api/v1/frei").json()["frei"] == 3


@pytest.mark.parametrize("content_type", ["text/plain", "application/x-www-form-urlencoded", None])
def test_S17_falscher_content_type(api, content_type):
    """Falscher oder fehlender Content-Type (Spez. 2.2)
    Erwartet: 415 content_type"""
    headers = {"Content-Type": content_type} if content_type else {}
    r = api.post("/api/v1/einfahrt", data='{"kz":"ZH 123456"}', headers=headers)
    assert r.status_code == 415
    assert fehlercode(r) == "content_type"


@pytest.mark.parametrize("body,code", [
    ({}, "kz_fehlt"),
    ({"kz": None}, "kz_fehlt"),
    ({"kz": ""}, "kz_fehlt"),
    ({"kz": 123456}, "kz_ungueltig"),
    ({"kz": True}, "kz_ungueltig"),
])
def test_S18_kz_im_body_fehlt_oder_falscher_typ(api, body, code):
    """kz im Body fehlt / null / leer / kein String (Spez. 2.5.3)
    Erwartet: 400 kz_fehlt bzw. kz_ungueltig"""
    r = api.post("/api/v1/einfahrt", json=body)
    assert r.status_code == 400
    assert fehlercode(r) == code


@pytest.mark.parametrize("wert", ["true", 1, None])
def test_S19_manuell_falscher_typ(api, wert):
    """manuell ist kein Boolean (Spez. 2.5.3)
    Erwartet: 400 manuell_ungueltig ("true" als String ist ungueltig)"""
    r = api.post("/api/v1/einfahrt", json={"kz": KZ, "manuell": wert})
    assert r.status_code == 400
    assert fehlercode(r) == "manuell_ungueltig"


def test_S20_doppelte_einfahrt(api):
    """Doppelte Einfahrt (Spez. 2.5.3, TF-08)
    Erwartet: 409 bereits_im_parkhaus, frei bleibt 2"""
    api.einfahren(KZ)
    r = api.post("/api/v1/einfahrt", json={"kz": KZ})
    assert r.status_code == 409
    assert fehlercode(r) == "bereits_im_parkhaus"
    assert api.get("/api/v1/frei").json()["frei"] == 2


def test_S21_parkhaus_voll(api):
    """Einfahrt bei vollem Parkhaus (Spez. 2.5.3, AK 5.3)
    Erwartet: 409 voll"""
    for kz in ["ZH 1", "ZH 2", "ZH 3"]:
        api.einfahren(kz)
    r = api.post("/api/v1/einfahrt", json={"kz": "ZH 4"})
    assert r.status_code == 409
    assert fehlercode(r) == "voll"


def test_S22_ausfahrt_nicht_bezahlt_oder_unbekannt(api):
    """Ausfahrt ohne Bezahlung / unbekannt (Spez. 2.5.4, AK 4.3)
    Erwartet: 409 nicht_bezahlt bzw. 404 unbekannt; Fahrzeug bleibt eingetragen"""
    api.einfahren(KZ)
    r = api.post("/api/v1/ausfahrt", json={"kz": KZ})
    assert r.status_code == 409
    assert fehlercode(r) == "nicht_bezahlt"
    assert api.get("/api/v1/frei").json()["frei"] == 2
    r = api.post("/api/v1/ausfahrt", json={"kz": "LU 4711"})
    assert r.status_code == 404
    assert fehlercode(r) == "unbekannt"


def test_S23_zahlen_nur_mit_post(api):
    """Bezahlen per GET (z.B. Link/Prefetch) ist nicht möglich (Spez. 2.5.6)
    Erwartet: GET /api/zahlen -> 405, Fahrzeug bleibt unbezahlt"""
    api.einfahren(KZ)
    r = api.get("/api/zahlen", params={"kz": KZ, "art": "twint", "ergebnis": "ok"})
    assert r.status_code == 405
    assert r.headers.get("Allow") == "POST"
    assert api.get("/api/v1/bezahlt", params={"kz": KZ}).json()["bezahlt"] is False


# ===========================================================================
# Grenzwerte
# ===========================================================================
@pytest.mark.parametrize("kz", ["ZH 1" * 250, "Z H 1 2 3 4 5 6" + " " * 30])
def test_S30_sehr_langes_kennzeichen(api, kz):
    """Sehr langes Kennzeichen (> 32 Zeichen) (Spez. 2.3)
    Erwartet: 400 kz_ungueltig (auch wenn es nach Entfernen der Leerzeichen gültig wäre)"""
    r = api.get("/api/v1/bezahlt", params={"kz": kz})
    assert r.status_code == 400
    assert fehlercode(r) == "kz_ungueltig"


@pytest.mark.parametrize("kz,gueltig", [
    ("ZH 1", True), ("ZH 999999", True), ("ABC 1", True),
    ("ZH 1000000", False), ("ABCD 1", False), ("Z 1", False),
])
def test_S31_grenzen_kennzeichenformat(api, kz, gueltig):
    """Grenzen des Kennzeichenformats (Spez. 2.3, TF-22)
    Erwartet: gültig -> 404 unbekannt (Format ok), ungültig -> 400 kz_ungueltig"""
    r = api.get("/api/v1/bezahlt", params={"kz": kz})
    if gueltig:
        assert (r.status_code, fehlercode(r)) == (404, "unbekannt")
    else:
        assert (r.status_code, fehlercode(r)) == (400, "kz_ungueltig")


@pytest.mark.parametrize("kz", ["ZÜ 123", "ZH-123", "ZH 12!3", "ZH\t123", "ZH 123 "])
def test_S32_sonderzeichen_und_umlaute(api, kz):
    """Sonderzeichen und Umlaute (Spez. 2.3)
    Erwartet: 400 kz_ungueltig"""
    r = api.get("/api/v1/bezahlt", params={"kz": kz})
    assert r.status_code == 400
    assert fehlercode(r) == "kz_ungueltig"


@pytest.mark.parametrize("abfrage", ["ZH 123456", "zh 123456", "Zh123456", "zH 123456"])
def test_S33_gross_kleinschreibung(api, abfrage):
    """Gross-/Kleinschreibung (Spez. 2.3)
    Erwartet: Fahrzeug wird gefunden, Antwort enthält normalisiert "ZH 123456" """
    api.einfahren("zh 123456")
    r = api.get("/api/v1/bezahlt", params={"kz": abfrage})
    assert r.status_code == 200
    assert r.json()["kz"] == KZ


@pytest.mark.parametrize("pfad", [
    "/api/v1/bezahlt?kz=%20ZH%20%20123456%20",
    "/api/v1/bezahlt?kz=ZH+123456",
    "/api/v1/bezahlt?kz=ZH123456",
])
def test_S34_leerzeichen(api, pfad):
    """Leerzeichen (auch als + kodiert) (Spez. 2.3)
    Erwartet: 200, kz="ZH 123456" """
    api.einfahren(KZ)
    r = api.get(pfad)
    assert r.status_code == 200
    assert r.json()["kz"] == KZ


def test_S35_body_zu_gross(api):
    """Request-Body grösser als 512 Byte (Spez. 2.2)
    Erwartet: 413 zu_gross"""
    body = '{"kz":"ZH 123456","x":"' + "a" * 600 + '"}'
    r = api.post("/api/v1/einfahrt", data=body, headers={"Content-Type": "application/json"})
    assert r.status_code == 413
    assert fehlercode(r) == "zu_gross"


# ===========================================================================
# Format
# ===========================================================================
def test_S40_content_type_immer_json(api):
    """Content-Type aller API-Antworten (Spez. 2.2)
    Erwartet: application/json bei 200, 400, 404, 405, 409"""
    api.einfahren(KZ)
    antworten = [
        api.get("/api/v1/bezahlt", params={"kz": KZ}),
        api.get("/api/v1/bezahlt"),
        api.get("/api/v1/bezahlt", params={"kz": "LU 1"}),
        api.post("/api/v1/bezahlt"),
        api.post("/api/v1/einfahrt", json={"kz": KZ}),
        api.get("/api/v1/frei"),
    ]
    assert [r.status_code for r in antworten] == [200, 400, 404, 405, 409, 200]
    for r in antworten:
        assert r.headers["Content-Type"].startswith("application/json")


def test_S41_felder_und_datentypen_bezahlt(api):
    """Felder und Datentypen von GET /bezahlt (Spez. 2.5.1)
    Erwartet: genau kz (String), bezahlt (Boolean, nicht "true"), gebuehr (Ganzzahl >= 0)"""
    api.einfahren(KZ)
    for bezahlen in (False, True):
        if bezahlen:
            api.bezahlen(KZ)
        j = api.get("/api/v1/bezahlt", params={"kz": KZ}).json()
        assert set(j) == {"kz", "bezahlt", "gebuehr"}
        assert isinstance(j["kz"], str)
        assert type(j["bezahlt"]) is bool
        assert type(j["gebuehr"]) is int and j["gebuehr"] >= 0


def test_S42_format_fehlerantwort(api):
    """Format der Fehlerantworten (Spez. 2.4)
    Erwartet: genau fehler (String) und text (String)"""
    for r in [api.get("/api/v1/bezahlt"), api.get("/api/v1/gibtsnicht"), api.post("/api/v1/frei")]:
        j = r.json()
        assert set(j) == {"fehler", "text"}
        assert isinstance(j["fehler"], str) and isinstance(j["text"], str)


def test_S43_kein_caching(api):
    """Antworten dürfen nicht gecacht werden (Spez. 2.2)
    Erwartet: Header Cache-Control: no-store"""
    r = api.get("/api/v1/frei")
    assert r.headers.get("Cache-Control") == "no-store"


def test_S44_datentypen_frei_einfahrt_ausfahrt(api):
    """Datentypen von /frei, /einfahrt, /ausfahrt (Spez. 2.5.2-2.5.4)
    Erwartet: Ganzzahlen und Booleans, keine Strings"""
    j = api.get("/api/v1/frei").json()
    assert type(j["frei"]) is int and type(j["kapazitaet"]) is int
    j = api.post("/api/v1/einfahrt", json={"kz": KZ}).json()
    assert type(j["manuell"]) is bool and type(j["frei"]) is int
    api.bezahlen(KZ)
    j = api.post("/api/v1/ausfahrt", json={"kz": KZ}).json()
    assert j["ausgefahren"] is True and type(j["frei"]) is int


# ===========================================================================
# Robustheit
# ===========================================================================
def test_S50_viele_anfragen_nacheinander(api):
    """200 Anfragen kurz nacheinander (Spez. 2.6)
    Erwartet: alle 200, alle Antworten korrekt, im Mittel < 100 ms pro Anfrage"""
    api.einfahren(KZ)
    start = time.time()
    fehler = 0
    for _ in range(200):
        r = api.get("/api/v1/bezahlt", params={"kz": KZ}, aufzeichnen=False)
        if r.status_code != 200 or r.json()["bezahlt"] is not False:
            fehler += 1
    dauer = time.time() - start
    api.verlauf.append(f"200x GET /api/v1/bezahlt -> {200 - fehler}x korrekt in {dauer:.2f} s "
                       f"(Mittel {dauer * 1000 / 200:.0f} ms)")
    assert fehler == 0
    assert dauer / 200 < 0.1


def test_S51_parallele_anfragen(api):
    """10 Clients gleichzeitig mit je 20 Anfragen (Spez. 2.6)
    Erwartet: alle 200 Anfragen beantwortet und korrekt"""
    api.einfahren(KZ)
    ergebnisse = []

    def client():
        for _ in range(20):
            try:
                r = api.get("/api/v1/bezahlt", params={"kz": KZ}, aufzeichnen=False)
                ergebnisse.append(r.status_code == 200 and r.json() == {"kz": KZ, "bezahlt": False, "gebuehr": 200})
            except Exception:
                ergebnisse.append(False)

    threads = [threading.Thread(target=client) for _ in range(10)]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    api.verlauf.append(f"10 Threads x 20 GET -> {sum(ergebnisse)}/{len(ergebnisse)} korrekt")
    assert len(ergebnisse) == 200 and all(ergebnisse)


def test_S52_anfrage_waehrend_bezahlung(api):
    """Abfragen während einer Bezahlung (Spez. 2.6)
    Erwartet: jede Antwort 200; zuerst nur false, nach der Zahlung nur noch true"""
    api.einfahren(KZ)
    antworten = []
    stopp = threading.Event()

    def abfragen():
        while not stopp.is_set():
            r = api.get("/api/v1/bezahlt", params={"kz": KZ}, aufzeichnen=False)
            antworten.append((r.status_code, r.json().get("bezahlt")))

    t = threading.Thread(target=abfragen)
    t.start()
    time.sleep(0.2)
    api.bezahlen(KZ)
    time.sleep(0.2)
    stopp.set()
    t.join()
    folge = [b for _, b in antworten]
    wechsel = folge.index(True) if True in folge else len(folge)
    api.verlauf.append(f"{len(folge)} Abfragen: {wechsel}x false, dann {len(folge) - wechsel}x true")
    assert all(s == 200 for s, _ in antworten)
    assert all(b is False for b in folge[:wechsel]) and all(b is True for b in folge[wechsel:])
    assert wechsel < len(folge)


def test_S53_reset_ergibt_bekannten_zustand(api):
    """Test-Endpunkt Reset (Spez. 2.5.5)
    Erwartet: nach Reset frei=3, vorher eingefahrenes Fahrzeug unbekannt"""
    api.einfahren(KZ)
    r = api.post("/api/v1/test/reset")
    assert r.status_code == 200 and r.json() == {"ok": True, "frei": 3}
    assert api.get("/api/v1/bezahlt", params={"kz": KZ}).status_code == 404


def test_S54_haengender_client_blockiert_nicht(api):
    """Ein Client öffnet eine Verbindung und sendet nichts (Spez. 2.6)
    Erwartet: andere Anfragen werden weiterhin beantwortet (< 5 s)"""
    url = urlparse(api.basis)
    haenger = socket.create_connection((url.hostname, url.port or 80))
    try:
        start = time.time()
        r = api.get("/api/v1/frei", timeout=10)
        dauer = time.time() - start
        api.verlauf.append(f"Antwort trotz haengender Verbindung nach {dauer:.1f} s")
        assert r.status_code == 200
        assert dauer < 5
    finally:
        haenger.close()
