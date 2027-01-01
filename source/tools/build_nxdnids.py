"""Build the built-in NXDN ID -> callsign table (tools/data/nxdnids.bin, embedded in the firmware by platformio.ini) from NXDN.csv
(RadioID.net list, https://www.pistar.uk/downloads/NXDN.csv: RADIO_ID,CALLSIGN,FIRST_NAME,...). Only the ID and callsign are kept.
Layout: sorted 7-byte records (u16 id LE, then the callsign as a 5-byte LE base-37 number: 1-26 = A-Z, 27-36 = 0-9, first letter in the lowest digit). Run:  python tools/build_nxdnids.py"""
import os, re, struct
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
recs, bad = {}, 0
for line in open('tools/data/NXDN.csv', encoding='utf-8', errors='replace'):
    p = line.strip().split(',')
    if len(p) < 2 or not p[0].isdigit(): continue
    cs = p[1].strip().upper()
    if 0 < int(p[0]) < 65536 and re.fullmatch('[A-Z0-9]{3,7}', cs): recs[int(p[0])] = cs
    else: bad += 1
with open('tools/data/nxdnids.bin', 'wb') as f:
    for i in sorted(recs):
        v = 0
        for c in reversed(recs[i]): v = v * 37 + (ord(c) - 64 if c.isalpha() else ord(c) - 48 + 27)
        f.write(struct.pack('<H', i) + v.to_bytes(5, 'little'))
print(len(recs), 'records,', bad, 'bad lines,', 7 * len(recs), 'bytes')
