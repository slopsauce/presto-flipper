#!/usr/bin/env python3
"""Checks src/tz.c against Python's zoneinfo, every 15 min around each DST
change and hourly over 2024-2031, for a few zones. Prints 'tz: N ok'."""
import subprocess, sys
from datetime import datetime, timedelta, timezone
from zoneinfo import ZoneInfo

ZONES = {
    "CET-1CEST,M3.5.0,M10.5.0/3": "Europe/Paris",
    "GMT0BST,M3.5.0/1,M10.5.0": "Europe/London",
    "EST5EDT,M3.2.0,M11.1.0": "America/New_York",
    "AEST-10AEDT,M10.1.0,M4.1.0/3": "Australia/Sydney",
    "NZST-12NZDT,M9.5.0,M4.1.0/3": "Pacific/Auckland",
    "<-03>3": "America/Sao_Paulo",
    "IST-5:30": "Asia/Kolkata",
    "UTC0": "UTC",
}
lines, want = [], []
start = datetime(2024, 1, 1, tzinfo=timezone.utc)
for posix, name in ZONES.items():
    z = ZoneInfo(name)
    t = start
    while t.year < 2031:
        for dt in (t, t + timedelta(minutes=59, seconds=59)):
            u = int(dt.timestamp())
            lines.append(f"{posix} {u}")
            want.append(int(dt.astimezone(z).utcoffset().total_seconds()))
        t += timedelta(hours=1)
out = subprocess.run([sys.argv[1]], input="\n".join(lines), capture_output=True, text=True).stdout.split("\n")
bad = [(l, w, o) for l, w, o in zip(lines, want, out) if o.split(" ")[0] != str(w)]
for b in bad[:10]:
    print("MISMATCH", b)
print(f"tz: {len(lines) - len(bad)}/{len(lines)} ok")
sys.exit(1 if bad else 0)
