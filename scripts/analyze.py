#!/usr/bin/python3
"""usage: analyze.py LOGFILE  -- check a capture.py log: timing against the host clock, frames, carrier"""
import datetime as dt
import re
import statistics as st
import sys

lag, errs, amps, periods, widths, frames = [], [], {"rise": set(), "fall": set()}, set(), {}, {}
symbols, last, bad = {}, None, []
for line in open(sys.argv[1]):
    host, _, text = line.rstrip("\n").partition(" ")
    host = float(host)
    m = re.match(r"frame (\S+ \S+) JST\S* \w+ doy=\d+: ([01MC]{60})", text)
    if m:
        frames[m[1][-5:]] = m[2]
    m = re.match(r"(\d\d):(\d\d):(\d\d) JST(?:([+-])(\d\d):(\d\d))? s(\d\d) (\S) .*?rise\+(-?\d+)us T=([\d.]+) .*amp=([\d.]+)", text)
    if m:
        shift = dt.timedelta(hours=int(m[5] or 0), minutes=int(m[6] or 0))
        tz = dt.timezone(dt.timedelta(hours=9) + (-shift if m[4] == "-" else shift))
        now = dt.datetime.fromtimestamp(host, tz)
        t = now.replace(hour=int(m[1]), minute=int(m[2]), second=int(m[3]), microsecond=0)
        sec = t.timestamp()
        if sec - host > 43200:
            sec -= 86400
        lag.append((host - sec) * 1000)
        if last is not None and sec - last[0] != 1:
            bad.append("gap before %s" % text[:8])
        last = (sec, m[8], host)
        errs.append(int(m[9]))
        key = "%s:%s" % (m[1], m[2])
        if key in frames and frames[key][int(m[7])] != m[8]:
            bad.append("symbol differs from frame at " + text[:8])
        if m[8] != "C":
            amps["rise"].add(float(m[11]))
            periods.add(float(m[10]))
        continue
    m = re.match(r"\s+fall\+(-?\d+)us T=([\d.]+) .*amp=([\d.]+)", text)
    if m and last:
        errs.append(int(m[1]))
        amps["fall"].add(float(m[3]))
        periods.add(float(m[2]))
        widths.setdefault(last[1], []).append((host - last[2]) * 1000)

print("seconds logged: %d, problems: %s" % (len(lag), bad or "none"))
print("line arrival after host second, ms: min %.1f median %.1f max %.1f" % (min(lag), st.median(lag), max(lag)))
print("on-device edge lateness us: max", max(errs))
print("carrier period cycles:", sorted(periods), " amplitude full:", sorted(amps["rise"]), "low:", sorted(amps["fall"]))
for sym, w in sorted(widths.items()):
    print("symbol %s: n=%d width as seen by host, median %.1f ms (%.1f..%.1f)" % (sym, len(w), st.median(w), min(w), max(w)))
print("full frames seen:", [k for k in frames])
