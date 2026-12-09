#!/usr/bin/env python3
"""Iconen van BKOS Brug (app/): Brendans BK-logo, donkergroene ovaal met beige letters.

Bron: logo.svg van de startpagina (brennyc86.github.io): gespiegelde B en K die samen één steel delen.
Daar is het een beige ovaal met uitgespaarde letters; hier omgedraaid (ovaal donkergroen, letters beige).

Voor de vierkante iconen is de ovaal minder langgerekt (1,5 : 1 i.p.v. 3 : 1) zodat de letters op een
beginscherm/tabblad groot genoeg zijn; letters en steel zijn exact die van het logo. app/logo.svg is het
logo in de echte verhoudingen (voor op het startscherm van de app).

    python3 tools/maak_app_iconen.py            # alleen de SVG's
    CHROME=/pad/naar/chrome-headless-shell NODE_PATH=.../node_modules python3 tools/maak_app_iconen.py
                                                # ook de PNG's (headless Chrome via playwright-core)
Daarna tools/maak_app.py draaien (kopieert alles ook naar de startpagina).
"""
import json, os, pathlib, subprocess, tempfile

GROEN, BEIGE = "#1c4030", "#d8c48e"
root = pathlib.Path(__file__).resolve().parent.parent
app = root / "app"

LETTERS = (f'<g fill="none" stroke="{BEIGE}" stroke-linecap="round" stroke-linejoin="round">'
           '<path d="M150 17V83" stroke-width="6"/>'                                   # gedeelde steel
           '<g stroke-width="10"><path d="M150 22H126C100 22 100 50 126 50H150"/>'     # gespiegelde B
           '<path d="M150 50H122C92 50 92 78 122 78H150"/>'
           '<path d="M152 58L196 22"/><path d="M170 43L200 78"/></g></g>')            # K


def vierkant(rx, ry, schaal, achtergrond):
    bg = f'<rect width="300" height="300" fill="{achtergrond}"/>' if achtergrond else ''
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 300 300">{bg}'
            f'<g transform="translate(150 150) scale({schaal}) translate(-150 -50)">'
            f'<ellipse cx="150" cy="50" rx="{rx}" ry="{ry}" fill="{GROEN}"/>{LETTERS}</g></svg>\n')


svgs = {
    "icoon.svg": vierkant(95, 62, 1.45, BEIGE),            # beginscherm (iOS/Android 'any')
    "icoon-maskable.svg": vierkant(95, 62, 1.15, BEIGE),   # Android-masker: binnen de veilige 80 %-cirkel
    "favicon.svg": vierkant(98, 64, 1.52, None),           # tabblad, doorzichtig
    "logo.svg": ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 300 100">'
                 f'<ellipse cx="150" cy="50" rx="150" ry="50" fill="{GROEN}"/>{LETTERS}</svg>\n'),
}
for naam, inh in svgs.items():
    (app / naam).write_text(inh, encoding="utf-8")

(app / "manifest.webmanifest").write_text(json.dumps({
    "name": "BKOS Online connect",
    "short_name": "BKOS Online",
    "description": "Je boordcomputer overal bedienen",
    "start_url": "./",
    "scope": "./",
    "display": "standalone",
    "background_color": "#0f2419",
    "theme_color": "#0f2419",
    "icons": [
        {"src": "icon-192.png", "sizes": "192x192", "type": "image/png", "purpose": "any"},
        {"src": "icon-512.png", "sizes": "512x512", "type": "image/png", "purpose": "any"},
        {"src": "icon-maskable-512.png", "sizes": "512x512", "type": "image/png", "purpose": "maskable"},
        {"src": "favicon.svg", "sizes": "any", "type": "image/svg+xml", "purpose": "any"},
    ],
}, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
print("SVG's + manifest geschreven")

PNGS = [("icoon.svg", "icon-512.png", 512), ("icoon.svg", "icon-192.png", 192),
        ("icoon.svg", "apple-touch-icon.png", 180), ("icoon-maskable.svg", "icon-maskable-512.png", 512),
        ("favicon.svg", "favicon-32.png", 32), ("favicon.svg", "favicon-16.png", 16)]
RENDER_JS = r"""
const { chromium } = require('playwright-core'); const fs = require('fs');
(async () => {
  const b = await chromium.launch({ executablePath: process.env.CHROME, args: ['--no-sandbox'] });
  const p = await b.newPage();
  for (const [inp, uit, n] of JSON.parse(process.argv[2])) {
    await p.setViewportSize({ width: n, height: n });
    const d = Buffer.from(fs.readFileSync(inp)).toString('base64');
    await p.setContent(`<body style="margin:0;background:transparent"><img src="data:image/svg+xml;base64,${d}" style="width:${n}px;height:${n}px;display:block">`);
    await p.waitForTimeout(50);
    await p.screenshot({ path: uit, omitBackground: true, clip: { x: 0, y: 0, width: n, height: n } });
  }
  await b.close();
})();
"""
if os.environ.get("CHROME"):
    with tempfile.NamedTemporaryFile("w", suffix=".js", delete=False) as f:
        f.write(RENDER_JS)
    taken = [[str(app / a), str(app / b), n] for a, b, n in PNGS]
    subprocess.run(["node", f.name, json.dumps(taken)], check=True)
    os.unlink(f.name)
    print("PNG's gerenderd:", ", ".join(b for _, b, _ in PNGS))
else:
    print("CHROME niet gezet: PNG's niet opnieuw gemaakt")
