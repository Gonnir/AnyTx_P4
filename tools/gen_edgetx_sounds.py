#!/usr/bin/env python3
"""Az EdgeTX angol hangcsomag (edgetx-sdcard-sounds, voices/en-US.csv) leírásából:
  - src/audio/edgetx_en.h   : fájl -> azonosító -> szöveg táblázat (a firmware ebből építi a katalógust)
  - src/audio/edgetx_ids.h  : a motor által használt azonosítók (időzítők, link, akku ...)
  - web/AnyTxCompanion.html : a webes szerkesztő névtáblája (a /*ETX-NAMES*/ jelölők között)

Azonosítók (sávszámok) - VÁLTOZATLANOK MARADJANAK, a beállítások ezeket tárolják:
  1..100   SYSTEM/0000..0099 (a kimondott 0..99 szám: SPOKEN_NUMBER_BASE + N, mint eddig)
  111..123 a régi alapértelmezett eseményhangok helyén a megfelelő EdgeTX-fájl (így a meglévő
           beállítások és alapértékek változtatás nélkül jók)
  1000+N   minden más sor, N = a CSV "String ID" oszlopa
  2000..2999 (futásidőben) a csomagban nem szereplő, saját .wav/.mp3 fájlok a nyelvi mappában
"""
import csv, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
rows = list(csv.DictReader(open(os.path.join(HERE, 'edgetx-en-US.csv'), encoding='utf-8')))

COMPAT = {  # régi (OpenI6X-szerű) sávszám -> EdgeTX SYSTEM-fájl
    111: 'minute0.wav', 112: 'minute1.wav', 113: 'timovr1.wav', 114: 'hello.wav', 115: 'telemok.wav',
    116: 'telemko.wav', 117: 'thralert.wav', 118: 'rssi_org.wav', 119: 'rssi_red.wav', 120: 'maxtrim.wav',
    121: 'mintrim.wav', 122: 'midtrim.wav', 123: 'inactiv.wav',
}
for n in range(100): COMPAT[1 + n] = '%04d.wav' % n
sys_compat = {v: k for k, v in COMPAT.items()}

ent = []
for r in rows:
    path = (r['Path'] + '/' if r['Path'] else '') + r['Filename']
    fid = sys_compat.get(r['Filename']) if r['Path'] == 'SYSTEM' else None
    if fid is None: fid = 1000 + int(r['String ID'])
    txt = r['Source text'].strip()
    ctx = r['Context'].strip().lower()
    ent.append((fid, path, txt, ctx))
ids = [e[0] for e in ent]; assert len(ids) == len(set(ids)), 'duplicate id'
assert max(ids) < 2000
ent.sort()

def cstr(s): return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'
with open(os.path.join(ROOT, 'src/audio/edgetx_en.h'), 'w') as f:
    f.write('#pragma once\n// GENERÁLT FÁJL - tools/gen_edgetx_sounds.py (forrás: tools/edgetx-en-US.csv, EdgeTX 2.12 hangcsomag)\n')
    f.write('// Az SD-kártyán: /SOUNDS/en/SYSTEM/... és /SOUNDS/en/... (pontosan a hangcsomag zip-jének szerkezete).\n')
    f.write('#include <stdint.h>\n\nstruct EtxSound { uint16_t id; const char* file; const char* text; const char* ctx; };\n\n')
    f.write('static const EtxSound EDGETX_EN[] = {\n')
    for fid, path, txt, ctx in ent: f.write('    { %d, %s, %s, %s },\n' % (fid, cstr(path), cstr(txt), cstr(ctx)))
    f.write('};\nstatic const int EDGETX_EN_COUNT = %d;\n' % len(ent))

def idof(fn):
    for fid, path, txt, ctx in ent:
        if path.split('/')[-1] == fn: return fid
    raise KeyError(fn)
named = {
    'ETX_HELLO': 'hello.wav', 'ETX_TELEM_OK': 'telemok.wav', 'ETX_TELEM_LOST': 'telemko.wav', 'ETX_TELEM_CONN': 'telemco.wav',
    'ETX_THR_ALERT': 'thralert.wav', 'ETX_SW_ALERT': 'swalert.wav', 'ETX_RSSI_LOW': 'rssi_org.wav', 'ETX_RSSI_CRIT': 'rssi_red.wav',
    'ETX_TRIM_MAX': 'maxtrim.wav', 'ETX_TRIM_MIN': 'mintrim.wav', 'ETX_TRIM_MID': 'midtrim.wav', 'ETX_INACTIVE': 'inactiv.wav',
    'ETX_MINUTE': 'minute0.wav', 'ETX_MINUTES': 'minute1.wav', 'ETX_SECOND': 'second0.wav', 'ETX_SECONDS': 'second1.wav',
    'ETX_TIMER1_OVER': 'timovr1.wav', 'ETX_TIMER2_OVER': 'timovr2.wav', 'ETX_TIMER3_OVER': 'timovr3.wav',
    'ETX_TIMER1_RESET': 'timrs1.wav', 'ETX_TIMER2_RESET': 'timrs2.wav', 'ETX_TIMER3_RESET': 'timrs3.wav',
    'ETX_TX_BAT_LOW': 'lowbatt.wav', 'ETX_BAT_CRIT': 'clobat.wav', 'ETX_WARNING': 'warnng.wav',
}
with open(os.path.join(ROOT, 'src/audio/edgetx_ids.h'), 'w') as f:
    f.write('#pragma once\n// GENERÁLT FÁJL - tools/gen_edgetx_sounds.py. Az EdgeTX hangcsomag néhány fájljának sávszáma.\n')
    f.write('// 1..100 = a kimondott 0..99 szám (SYSTEM/0000..0099), 111..123 = a régi eseményhangok helyén.\n\n')
    for k, v in named.items(): f.write('#define %-18s %d   // %s\n' % (k, idof(v), v))

# a webes szerkesztő névtáblája
web = os.path.join(ROOT, 'web/AnyTxCompanion.html')
if os.path.exists(web):
    s = open(web, encoding='utf-8').read()
    js = 'const ETX_NAMES = {' + ','.join('%d:%s' % (fid, cstr(txt)) for fid, path, txt, ctx in ent) + '};'
    new, n = re.subn(r'/\*ETX-NAMES\*/.*?/\*/ETX-NAMES\*/', lambda m: '/*ETX-NAMES*/' + js + '/*/ETX-NAMES*/', s, flags=re.S)
    if n == 1: open(web, 'w', encoding='utf-8').write(new); print('web: names updated')
    else: print('web: marker not found (skipped)')
print(len(ent), 'sounds;', 'ids', min(ids), '..', max(ids))
