"""Gemeinsame Fixtures fuer die Black-Box-Tests der Kassen-Schnittstelle.

Ziel der Tests:
  * KASSE_URL gesetzt (z.B. http://192.168.42.1)  -> echter Kassen-Pico
  * sonst wird der Kassen-Simulator (tools/kassen-simulator) automatisch gebaut
    bzw. gestartet und nach den Tests beendet.

Bekannter Zustand vor JEDEM Test: POST /api/v1/test/reset (leeres Parkhaus).

Fuer das Testprotokoll werden pro Testfall die gesendeten Anfragen und die
erhaltenen Antworten aufgezeichnet (testergebnisse.json).
"""
import json
import os
import socket
import subprocess
import sys
import time
from pathlib import Path

import pytest
import requests

WURZEL = Path(__file__).resolve().parents[2]
SIMULATOR = WURZEL / "tools" / "kassen-simulator" / ("kassen_simulator.exe" if os.name == "nt" else "kassen_simulator")
TIMEOUT = 3  # Sekunden pro Anfrage

_ergebnisse = []


def _freier_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def _warte_bis_bereit(url, sekunden=10):
    ende = time.time() + sekunden
    while time.time() < ende:
        try:
            requests.get(url + "/api/v1/frei", timeout=1)
            return
        except requests.RequestException:
            time.sleep(0.1)
    raise RuntimeError(f"Kasse unter {url} antwortet nicht")


@pytest.fixture(scope="session")
def basis_url():
    url = os.environ.get("KASSE_URL")
    if url:
        _warte_bis_bereit(url.rstrip("/"))
        yield url.rstrip("/")
        return
    if not SIMULATOR.exists():
        bauen = SIMULATOR.parent / ("bauen.ps1" if os.name == "nt" else "bauen.sh")
        befehl = ["powershell", "-ExecutionPolicy", "Bypass", "-File", str(bauen)] if os.name == "nt" else ["sh", str(bauen)]
        subprocess.run(befehl, check=True)
    port = _freier_port()
    log = open(WURZEL / "tests" / "schnittstelle" / "simulator.log", "w", encoding="utf-8")
    prozess = subprocess.Popen([str(SIMULATOR), str(port)], stdout=log, stderr=subprocess.STDOUT)
    url = f"http://127.0.0.1:{port}"
    try:
        _warte_bis_bereit(url)
        yield url
    finally:
        prozess.terminate()
        prozess.wait()
        log.close()


class Api:
    """Duenne Huelle um requests: Basis-URL, Timeout, Aufzeichnung fuers Protokoll."""

    def __init__(self, basis):
        self.basis = basis
        self.verlauf = []

    def anfrage(self, methode, pfad, aufzeichnen=True, **kwargs):
        kwargs.setdefault("timeout", TIMEOUT)
        r = requests.request(methode, self.basis + pfad, **kwargs)
        if aufzeichnen:
            body = r.text if len(r.text) <= 120 else r.text[:117] + "..."
            self.verlauf.append(f"{methode} {pfad} -> {r.status_code} {body}")
        return r

    def get(self, pfad, **kw):
        return self.anfrage("GET", pfad, **kw)

    def post(self, pfad, **kw):
        return self.anfrage("POST", pfad, **kw)

    # --- Testdaten herstellen (ueber die Schnittstelle selbst) ---
    def einfahren(self, kz, manuell=False):
        r = self.post("/api/v1/einfahrt", json={"kz": kz, "manuell": manuell}, aufzeichnen=False)
        assert r.status_code == 200, r.text
        return r

    def bezahlen(self, kz, art="twint"):
        r = self.post("/api/zahlen", params={"kz": kz, "art": art, "ergebnis": "ok"}, aufzeichnen=False)
        assert r.json()["ok"] is True, r.text
        return r.json()["betrag"]


@pytest.fixture
def api(basis_url, request):
    a = Api(basis_url)
    r = a.post("/api/v1/test/reset", aufzeichnen=False)   # bekannter Ausgangszustand
    assert r.status_code == 200, "Reset nicht moeglich - Testmodus aktiv?"
    request.node._api = a
    return a


@pytest.hookimpl(hookwrapper=True)
def pytest_runtest_makereport(item, call):
    ausgang = yield
    bericht = ausgang.get_result()
    if bericht.when == "call" or (bericht.when == "setup" and bericht.outcome != "passed"):
        api = getattr(item, "_api", None)
        doc = (item.function.__doc__ or "").strip()
        erwartet = ""
        for zeile in doc.splitlines():
            if zeile.strip().lower().startswith("erwartet:"):
                erwartet = zeile.split(":", 1)[1].strip()
        _ergebnisse.append({
            "id": item.name.split("_")[1],
            "name": item.name,
            "titel": doc.splitlines()[0] if doc else item.name,
            "erwartet": erwartet,
            "tatsaechlich": api.verlauf if api else [],
            "status": "OK" if bericht.passed else "NOK",
            "meldung": str(bericht.longrepr).splitlines()[-1] if bericht.failed else "",
        })


def pytest_sessionfinish(session, exitstatus):
    ziel = WURZEL / "tests" / "schnittstelle" / "testergebnisse.json"
    ziel.write_text(json.dumps({
        "datum": time.strftime("%Y-%m-%d %H:%M"),
        "ziel": os.environ.get("KASSE_URL", "Kassen-Simulator (127.0.0.1)"),
        "python": sys.version.split()[0],
        "requests": requests.__version__,
        "pytest": pytest.__version__,
        "ergebnisse": _ergebnisse,
    }, ensure_ascii=False, indent=2), encoding="utf-8")
