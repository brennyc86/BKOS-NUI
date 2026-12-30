#!/usr/bin/env python3
"""Maakt een nagebootste Polarsteps-export (user_data.zip) voor de browsertest: twee reizen (zomer 2025 en 2024),
trip.json + locations.json per reis (deflate), een 'foto' die niet gelezen mag worden, en user/user.json.
Gebruik: python3 tools/test_polarsteps/maak_zip.py <uit.zip>"""
import json, sys, zipfile, os
def lijn(a, b, t0, t1, n): return [{"lat": a[0] + (b[0]-a[0])*i/n, "lon": a[1] + (b[1]-a[1])*i/n, "time": t0 + (t1-t0)*i/n} for i in range(n+1)]
def stap(i, naam, ll, t, d=""): return {"id": i, "display_name": naam, "description": d, "start_time": t, "end_time": None, "is_deleted": False,
    "location": {"name": naam, "detail": "Nederland", "country_code": "NL", "lat": ll[0], "lon": ll[1]}, "supertype": "normal", "type": 1}
H, TS, VL, AMS = (53.175, 5.415), (53.362, 5.218), (53.296, 5.088), (52.37, 4.90)
def reis(tid, naam, T0):
    trip = {"id": tid, "name": naam, "slug": naam.lower().replace(" ", "-"), "start_date": T0, "end_date": T0 + 4*86400, "total_km": 160,
            "timezone_id": "Europe/Amsterdam", "all_steps": [stap(tid*10+1, "Harlingen", H, T0), stap(tid*10+2, "Terschelling", TS, T0+6*3600, "Gezeild met 4 bft"),
            stap(tid*10+3, "Vlieland", VL, T0+86400+5*3600), stap(tid*10+4, "Amsterdam", AMS, T0+3*86400+4*3600, "Met de auto naar huis")]}
    loc = {"locations": lijn(H, TS, T0+600, T0+5*3600, 150) + lijn(TS, VL, T0+86400+3600, T0+86400+4*3600, 80) + lijn(VL, AMS, T0+3*86400, T0+3*86400+5400, 80)}
    return trip, loc
with zipfile.ZipFile(sys.argv[1], "w") as z:
    z.writestr("user_data/user/user.json", json.dumps({"id": 1, "first_name": "Test"}), compress_type=zipfile.ZIP_STORED)
    for tid, naam, T0 in ((25, "Wadden zomer 2025", 1751360400), (24, "Zomer 2024", 1719824400)):
        trip, loc = reis(tid, naam, T0)
        d = f"user_data/trip/{trip['slug']}_{tid}"
        z.writestr(d + "/trip.json", json.dumps(trip), compress_type=zipfile.ZIP_DEFLATED)
        z.writestr(d + "/locations.json", json.dumps(loc), compress_type=zipfile.ZIP_DEFLATED)
        z.writestr(d + f"/harlingen_{tid*10+1}/photos/foto.jpg", os.urandom(300000), compress_type=zipfile.ZIP_STORED)
print("ok", sys.argv[1])
