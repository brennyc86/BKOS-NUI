#!/usr/bin/env python3
"""Maakt gzip-versies van de webapp-pagina's voor de firmware (minder flash, sneller over de hotspot).

  BKOS_NUI/webapp_html.h        -> BKOS_NUI/webapp_html_gz.h        (WEBAPP_HTML_GZ, WEBAPP_HTML_GZ_LEN)
  BKOS_NUI/webapp_haven_html.h  -> BKOS_NUI/webapp_haven_html_gz.h  (WEBAPP_HAVEN_HTML_GZ, ..._LEN)

De platte .h blijft de bron (ook voor tools/maak_app.py). De CI draait dit script vóór het compileren,
dus de firmware klopt altijd met de bron; na een wijziging ook zelf draaien en de _gz.h meecommitten.
webapp.ino stuurt de gzip-versie met Content-Encoding: gzip (zoals /bkos_scherm.js al deed).
Scheelt ±150 KB flash: daardoor past de firmware weer op de classic ESP32 (WROOM/CYD, 1,9 MB).
"""
import gzip, pathlib, re, sys

root = pathlib.Path(__file__).resolve().parent.parent / "BKOS_NUI"
for bron, naam in (("webapp_html.h", "WEBAPP_HTML"), ("webapp_haven_html.h", "WEBAPP_HAVEN_HTML")):
    tekst = (root / bron).read_text(encoding="utf-8")
    m = re.search(r'R"HTMLPAGE\((.*)\)HTMLPAGE"', tekst, re.S)
    if not m:
        sys.exit(bron + ": HTMLPAGE-blok niet gevonden")
    gz = gzip.compress(m.group(1).encode("utf-8"), compresslevel=9, mtime=0)
    doel = root / bron.replace(".h", "_gz.h")
    regels = ["// GEGENEREERD door tools/genereer_webapp_gz.py uit " + bron + " — niet met de hand wijzigen.",
              "#pragma once", "#include <pgmspace.h>",
              "static const uint8_t " + naam + "_GZ[] PROGMEM = {"]
    for i in range(0, len(gz), 24):
        regels.append(",".join(str(b) for b in gz[i:i + 24]) + ",")
    regels.append("};")
    regels.append("static const size_t " + naam + "_GZ_LEN = " + str(len(gz)) + ";")
    doel.write_text("\n".join(regels) + "\n", encoding="utf-8")
    print(doel.name, len(m.group(1).encode("utf-8")), "->", len(gz), "bytes")
