"""World map picture and callsign -> place table for the caller map: writes src/world_land.h and src/world_places.h.
  tools/data/ne_50m_land.geojson   Natural Earth 1:50m land (public domain)
  tools/data/ne_50m_admin_0_countries.geojson  Natural Earth 1:50m countries (public domain), for the borders
  tools/data/cty.csv               AD1C country file from country-files.com (free licence: tools/data/cty_copyright.txt)
Only prefixes are used, not the file's list of individual callsigns. Run from the project folder: python tools/build_world.py"""
import json, re

TOP, BOT, UNIT = 84, -58, 180                     # the world view's edges in degrees; coordinates are stored in 1/180 degree
TOL, MINAREA = 0.03, 0.004                        # outline accuracy in degrees; smallest island kept, in square degrees

def simplify(p):                                  # Douglas-Peucker, without recursion
    keep = {0, len(p) - 1}; todo = [(0, len(p) - 1)]
    while todo:
        i, j = todo.pop(); (x0, y0), (x1, y1) = p[i], p[j]; dx, dy = x1 - x0, y1 - y0; n = dx * dx + dy * dy; far, at = 0, 0
        for k in range(i + 1, j):
            x, y = p[k][0] - x0, p[k][1] - y0
            t = max(0, min(1, (x * dx + y * dy) / n)) if n else 0
            d = (x - t * dx) ** 2 + (y - t * dy) ** 2
            if d > far: far, at = d, k
        if far > TOL * TOL: keep.add(at); todo += [(i, at), (at, j)]
    return [p[k] for k in sorted(keep)]

rings = []
for f in json.load(open('tools/data/ne_50m_land.geojson', encoding='utf-8'))['features']:
    g = f['geometry']
    for poly in ([g['coordinates']] if g['type'] == 'Polygon' else g['coordinates']):
        for k, ring in enumerate(poly):           # the first ring is the outline, the others are holes (the Caspian Sea)
            ring = [q[:2] for q in ring]
            area = sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(ring, ring[1:])) / 2
            if abs(area) < MINAREA or min(y for _, y in ring) > TOP + 6 or max(y for _, y in ring) < BOT - 14: continue
            if (area > 0) == (k > 0): ring = ring[::-1]                          # outlines one way round, holes the other
            half = len(ring) // 2                                                # closed ring: simplify it in two halves
            r = [(round(x * UNIT), round(y * UNIT)) for x, y in simplify(ring[:half + 1])[:-1] + simplify(ring[half:])]
            if len(r) > 3: rings.append(r)

# Borders: the edges two countries have in common (a coast belongs to one country only), joined into lines between the points where borders meet
own = {}
for i, f in enumerate(json.load(open('tools/data/ne_50m_admin_0_countries.geojson', encoding='utf-8'))['features']):
    g = f['geometry']
    for poly in ([g['coordinates']] if g['type'] == 'Polygon' else g['coordinates']):
        for ring in poly:
            for a, b in zip(ring, ring[1:]):
                a, b = tuple(a[:2]), tuple(b[:2])
                if a != b: own.setdefault((min(a, b), max(a, b)), set()).add(i)
near = {}
for (a, b), who in own.items():
    if len(who) > 1: near.setdefault(a, set()).add(b); near.setdefault(b, set()).add(a)
borders = []
def walk(a, b):
    line = [a]
    while True:
        near[a].discard(b); near[b].discard(a); line.append(b)
        if b in ends or not near[b]: break
        a, b = b, next(iter(near[b]))
    s = simplify(line) if line[0] != line[-1] else simplify(line[:len(line) // 2 + 1])[:-1] + simplify(line[len(line) // 2:])
    borders.append([(round(x * UNIT), round(y * UNIT)) for x, y in s])
ends = {p for p, n in near.items() if len(n) != 2}
for p in sorted(ends):
    while near[p]: walk(p, min(near[p]))
for p in sorted(near):                            # what is left are closed loops (Lesotho)
    while near[p]: walk(p, min(near[p]))

# Big countries: the number in the callsign gives a much better place than the middle of the country (its main city).
AREAS = {
    'Australia': {1: (-35.28, 149.13, 'Canberra'), 2: (-33.87, 151.21, 'New South Wales'), 3: (-37.81, 144.96, 'Victoria'), 4: (-27.47, 153.03, 'Queensland'),
                  5: (-34.93, 138.60, 'South Australia'), 6: (-31.95, 115.86, 'Western Australia'), 7: (-42.88, 147.33, 'Tasmania'), 8: (-12.46, 130.84, 'Northern Territory')},
    'New Zealand': {1: (-36.85, 174.76, 'Auckland'), 2: (-41.29, 174.78, 'Wellington'), 3: (-43.53, 172.64, 'Christchurch'), 4: (-45.87, 170.50, 'Dunedin')},
    'Canada': {1: (44.65, -63.57, 'Nova Scotia'), 2: (45.50, -73.57, 'Quebec'), 3: (43.65, -79.38, 'Ontario'), 4: (49.90, -97.14, 'Manitoba'),
               5: (50.45, -104.61, 'Saskatchewan'), 6: (51.05, -114.07, 'Alberta'), 7: (49.28, -123.12, 'British Columbia'),
               8: (62.45, -114.37, 'Northwest Territories'), 9: (45.96, -66.64, 'New Brunswick')},
    'Japan': {0: (37.92, 139.04, 'Shinetsu'), 1: (35.68, 139.69, 'Kanto, Tokyo'), 2: (35.18, 136.91, 'Tokai, Nagoya'), 3: (34.69, 135.50, 'Kansai, Osaka'),
              4: (34.39, 132.46, 'Chugoku, Hiroshima'), 5: (33.84, 132.77, 'Shikoku'), 6: (33.59, 130.40, 'Kyushu, Fukuoka'), 7: (38.27, 140.87, 'Tohoku, Sendai'),
              8: (43.06, 141.35, 'Hokkaido'), 9: (36.56, 136.66, 'Hokuriku')},
    'United States': {0: (39.10, -94.58, 'Central states'), 1: (42.36, -71.06, 'New England'), 2: (40.71, -74.00, 'New York, New Jersey'),
                      3: (39.95, -75.17, 'Pennsylvania, Maryland'), 4: (33.75, -84.39, 'South-east'), 5: (32.78, -96.80, 'Texas, south central'),
                      6: (34.05, -118.24, 'California'), 7: (40.76, -111.89, 'North-west, mountain'), 8: (39.96, -83.00, 'Michigan, Ohio'), 9: (41.88, -87.63, 'Illinois, Indiana')},
    'China': {0: (43.83, 87.62, 'Xinjiang, Tibet'), 1: (39.90, 116.40, 'Beijing'), 2: (43.88, 125.32, 'North-east'), 3: (39.13, 117.20, 'Tianjin, Hebei'),
              4: (31.23, 121.47, 'Shanghai, Jiangsu'), 5: (30.27, 120.15, 'Zhejiang, Fujian'), 6: (30.59, 114.30, 'Hubei, Henan'), 7: (23.13, 113.26, 'Guangdong, Hunan'),
              8: (30.57, 104.07, 'Sichuan, Yunnan'), 9: (34.34, 108.94, 'Shaanxi, Gansu')},
}
SPECIAL = {'VO1': (47.56, -52.71, 'Newfoundland'), 'VO2': (52.94, -66.91, 'Labrador'), 'VY0': (63.75, -68.52, 'Nunavut'),
           'VY1': (60.72, -135.06, 'Yukon'), 'VY2': (46.24, -63.13, 'Prince Edward Island')}

ents, pre = [], {}                                # ents: (country, area name, lat, lon, area set)
for line in open('tools/data/cty.csv', encoding='latin-1'):
    p = line.rstrip('\n').split(',')
    if len(p) < 10: continue
    name = re.sub(r'[^\x20-\x7e]', '', p[1])
    k = len(ents)
    ents.append((name, '', float(p[6]), -float(p[7]), list(AREAS).index(name) + 1 if name in AREAS else 0))      # the file counts west as positive
    if not p[0].startswith('*'): pre.setdefault(p[0], k)
    for a in p[9].strip().rstrip(';').split():
        if a.startswith('='): continue
        pre[re.sub(r'[(\[<{~].*$', '', a)] = k
assert all(any(e[0] == n for e in ents) for n in AREAS), 'a country name changed in cty.csv'
for a, (la, lo, n) in SPECIAL.items():
    assert ents[pre[a]][0] == 'Canada'
    ents.append(('Canada', n, la, lo, 0)); pre[a] = len(ents) - 1
pre = {a: k for a, k in pre.items() if re.fullmatch(r'[A-Z0-9]{1,6}', a)}
need = {}                                         # a prefix whose shorter form already gives the same answer is left out
for a in sorted(pre, key=len):
    s = next((need[a[:n]] for n in range(len(a) - 1, 0, -1) if a[:n] in need), None)
    if s != pre[a]: need[a] = pre[a]

HEAD = '// GENERATED by tools/build_world.py. Do not edit. %s\n#pragma once\n#include <stdint.h>\n'
with open('src/world_land.h', 'w', newline='\n') as f:
    f.write(HEAD % 'Land: Natural Earth 1:50m (public domain).')
    f.write('static const int WM_TOP = %d, WM_BOT = %d, WM_UNIT = %d, WM_NRINGS = %d;\n' % (TOP, BOT, UNIT, len(rings)))
    f.write('static const uint16_t WM_RING[] = {' + ','.join(str(len(r)) for r in rings) + '};      // points in each closed ring\n')
    f.write('static const int16_t WM_PTS[] = {      // longitude, latitude in 1/WM_UNIT degree\n')
    for r in rings: f.write(','.join('%d,%d' % p for p in r) + ',\n')
    f.write('};\nstatic const int WM_NBORDERS = %d;\nstatic const uint16_t WM_BORDER[] = {' % len(borders) + ','.join(str(len(r)) for r in borders) + '};      // points in each border line\n')
    f.write('static const int16_t WM_BPTS[] = {\n')
    for r in borders: f.write(','.join('%d,%d' % p for p in r) + ',\n')
    f.write('};\n')
with open('src/world_places.h', 'w', newline='\n') as f:
    f.write(HEAD % 'Prefixes: AD1C country file, (c) 1994- Jim Reisert AD1C (licence: tools/data/cty_copyright.txt).')
    f.write('struct WmPlace { const char* name; const char* area; float lat, lon; uint8_t set; };\nstatic const WmPlace WM_PLACES[] = {\n')
    for e in ents: f.write('  {"%s","%s",%.2ff,%.2ff,%d},\n' % e)
    f.write('};\nstruct WmArea { const char* name; float lat, lon; };\nstatic const WmArea WM_AREAS[][10] = {          // [set - 1][number in the callsign]\n')
    for n, a in AREAS.items():
        f.write('  { ' + ', '.join('{"%s",%.2ff,%.2ff}' % (a[i][2], a[i][0], a[i][1]) if i in a else '{nullptr,0,0}' for i in range(10)) + ' },   // %s\n' % n)
    f.write('};\nstruct WmPrefix { char p[7]; uint16_t place; };\nstatic const WmPrefix WM_PREFIXES[] = {          // sorted for a binary search\n')
    for a in sorted(need): f.write('{"%s",%d},' % (a, need[a]))
    f.write('\n};\nstatic const int WM_NPREFIX = %d;\n' % len(need))
print('%d borders, %d points' % (len(borders), sum(map(len, borders))))
print('%d outlines, %d points (%d bytes), %d places, %d of %d prefixes' % (len(rings), sum(map(len, rings)), 4 * sum(map(len, rings)), len(ents), len(need), len(pre)))
