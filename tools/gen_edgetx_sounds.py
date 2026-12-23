#!/usr/bin/env python3
"""From the description of the EdgeTX English sound pack (edgetx-sdcard-sounds, voices/en-US.csv):
  - src/audio/edgetx_en.h   : file -> id -> text table (the firmware builds the catalogue from this)
  - src/audio/edgetx_ids.h  : ids used by the engine (timers, link, battery ...)
  - web/AnyTxCompanion.html : name table of the web editor (between the /*ETX-NAMES*/ markers)

Ids (track numbers) - MUST STAY UNCHANGED, the settings store these:
  1..100   SYSTEM/0000..0099 (the spoken numbers 0..99: SPOKEN_NUMBER_BASE + N, as before)
  111..123 the matching EdgeTX file in place of the old default event sounds (so the existing
           settings and defaults are good without a change)
  1000+N   every other row, N = the "String ID" column of the CSV
  2000..2999 (at run time) own .wav/.mp3 files in the language folder that are not in the pack
"""
import csv, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
rows = list(csv.DictReader(open(os.path.join(HERE, 'edgetx-en-US.csv'), encoding='utf-8')))

COMPAT = {  # old (OpenI6X-like) track number -> EdgeTX SYSTEM file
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
    f.write('#pragma once\n// GENERATED FILE - tools/gen_edgetx_sounds.py (source: tools/edgetx-en-US.csv, EdgeTX 2.12 sound pack)\n')
    f.write('// On the SD card: /SOUNDS/en/SYSTEM/... and /SOUNDS/en/... (exactly the structure of the sound pack\'s zip).\n')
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
    f.write('#pragma once\n// GENERATED FILE - tools/gen_edgetx_sounds.py. Track numbers of some files of the EdgeTX sound pack.\n')
    f.write('// 1..100 = the spoken numbers 0..99 (SYSTEM/0000..0099), 111..123 = in the places of the old event sounds.\n\n')
    for k, v in named.items(): f.write('#define %-18s %d   // %s\n' % (k, idof(v), v))

# name table of the web editor
web = os.path.join(ROOT, 'web/AnyTxCompanion.html')
if os.path.exists(web):
    s = open(web, encoding='utf-8').read()
    js = 'const ETX_NAMES = {' + ','.join('%d:%s' % (fid, cstr(txt)) for fid, path, txt, ctx in ent) + '};'
    new, n = re.subn(r'/\*ETX-NAMES\*/.*?/\*/ETX-NAMES\*/', lambda m: '/*ETX-NAMES*/' + js + '/*/ETX-NAMES*/', s, flags=re.S)
    if n == 1: open(web, 'w', encoding='utf-8').write(new); print('web: names updated')
    else: print('web: marker not found (skipped)')
print(len(ent), 'sounds;', 'ids', min(ids), '..', max(ids))
