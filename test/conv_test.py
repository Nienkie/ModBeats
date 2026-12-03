#!/usr/bin/env python3
"""Compares the on-console C converter (conv/t_conv) with the PC converter on generated BeatSaver zips.
Usage: conv_test.py <venv-python-with-UnityPy> ... run from repo root; needs ffmpeg, template bundle path in $TEMPLATE."""
import hashlib, json, os, random, subprocess, sys, tempfile, zipfile, gzip
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
TEMPLATE = Path(os.environ['TEMPLATE'])
sys.path.insert(0, str(ROOT / 'pc' / 'engine' / 'tools'))
import additive_library as L
import UnityPy

def make_zip(path, info, maps, rate=48000, seconds=40, extra=None):
    tmp = Path(tempfile.mkdtemp())
    subprocess.run(['ffmpeg', '-nostdin', '-v', 'error', '-y', '-f', 'lavfi', '-i', f'sine=f=330:d={seconds}', '-ac', '2', '-ar', str(rate), '-c:a', 'libvorbis', str(tmp / 'song.egg.ogg')], check=True)
    subprocess.run(['ffmpeg', '-nostdin', '-v', 'error', '-y', '-f', 'lavfi', '-i', 'testsrc=s=640x480:d=1', '-frames:v', '1', str(tmp / 'cover.png')], check=True)
    with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED) as z:
        z.writestr('Info.dat', json.dumps(info))
        z.write(tmp / 'song.egg.ogg', 'song.egg'); z.write(tmp / 'cover.png', 'cover.png')
        for name, data in maps.items(): z.writestr(name, json.dumps(data))
        for name, data in (extra or {}).items(): z.writestr(name, data)

def info(bpm, diffs, mode='Standard', env='DefaultEnvironment', sets=None):
    ds = [{'_difficulty': d, '_difficultyRank': r, '_beatmapFilename': f, '_noteJumpMovementSpeed': njs, '_noteJumpStartBeatOffset': off} for d, r, f, njs, off in diffs]
    return {'_version': '2.1.0', '_songName': 'Café Test ☃', '_songSubName': '', '_songAuthorName': 'Tester', '_levelAuthorName': 'Me', '_beatsPerMinute': bpm, '_songTimeOffset': 0, '_shuffle': 0, '_shufflePeriod': 0.5,
            '_previewStartTime': 12, '_previewDuration': 8, '_songFilename': 'song.egg', '_coverImageFilename': 'cover.png', '_environmentName': env,
            '_difficultyBeatmapSets': sets or [{'_beatmapCharacteristicName': mode, '_difficultyBeatmaps': ds}]}

def v2map(n, seed):
    r = random.Random(seed)
    notes = [{'_time': 4 + i * 0.5, '_lineIndex': r.randint(0, 3), '_lineLayer': r.randint(0, 2), '_type': r.choice([0, 1, 1, 0, 3]), '_cutDirection': r.randint(0, 8)} for i in range(n)]
    walls = [{'_time': 8 + i * 4, '_lineIndex': r.randint(0, 2), '_type': r.randint(0, 1), '_duration': 1.5, '_width': r.randint(1, 2)} for i in range(5)] + [{'_time': 0, '_lineIndex': 0, '_type': 0, '_duration': 0, '_width': 0}]
    events = [{'_time': 4 + i, '_type': r.randint(0, 13), '_value': r.randint(0, 7), '_floatValue': r.choice([1.0, 0.5])} for i in range(30)] + [{'_time': 6, '_type': 5, '_value': 1}]
    return {'_version': '2.2.0', '_notes': notes, '_obstacles': walls, '_events': events, '_customData': {'_time': 3, '_bookmarks': []}}

def v3map(n, seed, bpm_events=False, boxes=False):
    r = random.Random(seed)
    d = {'version': '3.2.0', 'bpmEvents': ([{'b': 0, 'm': 120}, {'b': 16, 'm': 150}, {'b': 40, 'm': 100}] if bpm_events else []),
         'rotationEvents': [], 'colorNotes': [{'b': 4 + i * 0.5, 'x': r.randint(0, 3), 'y': r.randint(0, 2), 'c': r.randint(0, 1), 'd': r.randint(0, 8), 'a': 0, 'customData': None} for i in range(n)],
         'bombNotes': [{'b': 5 + i, 'x': 1, 'y': 1} for i in range(4)], 'obstacles': [{'b': 10 + i * 3, 'x': 1, 'y': 0, 'd': 2, 'w': 1, 'h': 5} for i in range(4)],
         'sliders': [{'b': 20, 'c': 0, 'x': 0, 'y': 0, 'd': 1, 'mu': 1, 'tb': 22, 'tx': 1, 'ty': 1, 'tc': 1, 'tmu': 1, 'm': 0}], 'burstSliders': [], 'waypoints': [],
         'basicBeatmapEvents': [{'b': 4 + i, 'et': r.randint(0, 4), 'i': r.randint(0, 7), 'f': 1} for i in range(10)],
         'colorBoostBeatmapEvents': [{'b': 8, 'o': True}, {'b': 16, 'o': False}],
         'lightColorEventBoxGroups': [], 'lightRotationEventBoxGroups': [], 'lightTranslationEventBoxGroups': [], 'vfxEventBoxGroups': [], '_fxEventsCollection': {'_fl': [], '_il': []}, 'basicEventTypesWithKeywords': {'d': []}, 'useNormalEventsAsCompatibleEvents': False}
    for n_ in d['colorNotes']: del n_['customData']
    if boxes:
        d['lightColorEventBoxGroups'] = [{'b': 8, 'g': 1, 'e': [{'f': {'f': 1, 'p': 1, 't': 0, 'r': 0, 'c': 1, 'n': 0, 's': 0, 'l': 0, 'd': 1}, 'w': 0.5, 'd': 1, 'r': 0.2, 't': 1, 'b': 0, 'i': 0, 'e': [{'b': 0, 'i': 0, 'c': 1, 's': 1, 'f': 1, 'sb': 0, 'sf': 0}]}]}]
    return d

CASES = {}
CASES['v2_three'] = (info(120, [('Easy', 1, 'EasyStandard.dat', 10, 0), ('Hard', 5, 'HardStandard.dat', 0, 0.5), ('ExpertPlus', 9, 'ExpertPlusStandard.dat', 18, -0.25)]),
                     {'EasyStandard.dat': v2map(40, 1), 'HardStandard.dat': v2map(90, 2), 'ExpertPlusStandard.dat': v2map(120, 3)}, 44100)
i3 = info(120, [('Expert', 7, 'ExpertStandard.dat', 16, 0)]); i3['_difficultyBeatmapSets'].append({'_beatmapCharacteristicName': 'OneSaber', '_difficultyBeatmaps': [{'_difficulty': 'Hard', '_difficultyRank': 5, '_beatmapFilename': 'HardOneSaber.dat', '_noteJumpMovementSpeed': 12, '_noteJumpStartBeatOffset': 0}]})
CASES['v3_bpm_onesaber'] = (i3, {'ExpertStandard.dat': v3map(100, 4, bpm_events=True), 'HardOneSaber.dat': v3map(60, 5)}, 48000)
CASES['v3_boxes'] = (info(120, [('Expert', 7, 'ExpertStandard.dat', 16, 0)], env='WeaveEnvironment'), {'ExpertStandard.dat': v3map(80, 6, boxes=True)}, 32000)
rv2 = v2map(60, 8); rv2['_events'] = [e for e in rv2['_events']] + [{'_time': 8, '_type': 15, '_value': 3}, {'_time': 12, '_type': 14, '_value': 6}, {'_time': 20, '_type': 15, '_value': 0}]
CASES['v2_360'] = (info(120, [('Expert', 7, 'Expert360Degree.dat', 16, 0)], mode='360Degree'), {'Expert360Degree.dat': rv2}, 44100)
rv3 = v3map(70, 9); rv3['rotationEvents'] = [{'b': 8, 'e': 0, 'r': 15}, {'b': 12, 'e': 1, 'r': -30}, {'b': 24, 'e': 0, 'r': 45}]
CASES['v3_90'] = (info(120, [('Hard', 5, 'Hard90Degree.dat', 14, 0)], mode='90Degree'), {'Hard90Degree.dat': rv3}, 48000)
rv3b = v3map(70, 10, bpm_events=True); rv3b['rotationEvents'] = [{'b': 8, 'e': 0, 'r': 15}, {'b': 30, 'e': 1, 'r': -15}]
CASES['v3_90_tempo'] = (info(120, [('Hard', 5, 'Hard90Degree.dat', 14, 0)], mode='90Degree'), {'Hard90Degree.dat': rv3b}, 48000)
bad = v2map(30, 7); bad['_events'].append({'_time': 5, '_type': 14, '_value': 2})
CASES['reject_rotation'] = (info(120, [('Expert', 7, 'ExpertStandard.dat', 16, 0)]), {'ExpertStandard.dat': bad}, 44100)

def parse(path):
    d = open(path, 'rb').read(); p = d.index(b'\n') + 1; p = d.index(b'\n', p) + 1; files = {}
    while d[p:p+4] == b'FILE':
        e = d.index(b'\n', p); _, n, h, name = d[p:e].decode().split(' ', 3); n = int(n); files[name] = d[e+1:e+1+n]; p = e + 1 + n
    assert d[p:] == b'END\n'; return files

def maps_of(bundle):
    e = UnityPy.load(bundle); bd = next(iter(e.files.values())); cab = [v for v in bd.files.values() if hasattr(v, 'objects')][0]
    lev = [o for o in cab.objects.values() if o.class_id == 114][0].read_typetree()
    def data(pid):
        t = cab.objects[pid].read_typetree(); return json.loads(gzip.decompress(t['m_Script'].encode('utf-8', 'surrogateescape')))
    out = {}
    for s in lev['_difficultyBeatmapSets']:
        for d in s['_difficultyBeatmaps']:
            out[(s['_beatmapCharacteristicSerializedName'], d['_difficulty'])] = (data(d['_beatmapAsset']['m_PathID']), data(d['_lightshowAsset']['m_PathID']))
    return out


def bake_map(m, base):
    """The PC keeps rotating V3 maps as they are (tempo changes stay); the console bakes the tempo. This puts the PC map in the baked form."""
    ev = sorted(m.get('bpmEvents') or [], key=lambda e: e['b']); T = [(0.0, 0.0, float(base))]
    for e in ev:
        if e['b'] == 0: T[0] = (0.0, 0.0, float(e['m']))
        else:
            b0, s0, m0 = T[-1]; T.append((float(e['b']), s0 + (e['b'] - b0) * 60 / m0, float(e['m'])))
    def baked(b):
        b0, s0, m0 = [x for x in T if x[0] <= b][-1]; return (s0 + (b - b0) * 60 / m0) * base / 60
    out = {}
    for k, v in m.items():
        if k in ('version', 'bpmEvents', '_fxEventsCollection', 'vfxEventBoxGroups', 'basicEventTypesWithKeywords'): continue
        if (isinstance(v, list) and not v) or v is False: continue
        if isinstance(v, list):
            rows = []
            for e in v:
                e = dict(e)
                if k == 'obstacles': e['d'] = baked(e['b'] + e['d']) - baked(e['b'])
                if 'tb' in e: e['tb'] = baked(e['tb'])
                if 'b' in e: e['b'] = baked(e['b'])
                rows.append(e)
            out[k] = rows
        else: out[k] = v
    return out
def close(a, b):
    if isinstance(a, dict) and isinstance(b, dict): return a.keys() == b.keys() and all(close(a[k], b[k]) for k in a)
    if isinstance(a, list) and isinstance(b, list): return len(a) == len(b) and all(close(x, y) for x, y in zip(a, b))
    if isinstance(a, (int, float)) and isinstance(b, (int, float)) and not isinstance(a, bool): return abs(a - b) < 1e-4
    return a == b
def same_native(p, c, base):
    pb, cb = bake_map(p[0], base), bake_map(c[0], base)
    cb = {k: v for k, v in cb.items() if not (isinstance(v, list) and not v) and v is not False}
    ls = lambda m: {k: v for k, v in m.items() if k not in ('version', 'basicEventTypesWithKeywords', '_fxEventsCollection', 'vfxEventBoxGroups') and not (isinstance(v, list) and not v) and v is not False}
    r = close(pb, cb) and close(ls(p[1]), ls(c[1]))
    if not r:
        for kk in set(pb) | set(cb):
            if not close(pb.get(kk), cb.get(kk)): print('      native diff', kk, str(pb.get(kk))[:150], '|', str(cb.get(kk))[:150])
        for kk in set(ls(p[1])) | set(ls(c[1])):
            if not close(ls(p[1]).get(kk), ls(c[1]).get(kk)): print('      light diff', kk, str(ls(p[1]).get(kk))[:150], '|', str(ls(c[1]).get(kk))[:150])
    return r

def main():
    sys.path.insert(0, str(ROOT / 'pc' / 'app'))
    fails = 0
    work = Path(tempfile.mkdtemp())
    for name, (inf, maps, rate) in CASES.items():
        z = work / (name + '.zip'); make_zip(z, inf, maps, rate=rate)
        usb = work / ('usb-' + name) / 'modbeats'; (usb / 'console').mkdir(parents=True); (usb / 'console' / 'template-source.bundle').write_bytes(TEMPLATE.read_bytes())
        py = subprocess.run([sys.executable, str(ROOT / 'pc' / 'app' / 'engine.py'), '--usb', str(usb), '--zip', str(z)], capture_output=True, text=True)
        cm = work / (name + '.c.modsong')
        cc = subprocess.run([str(ROOT / 'conv' / 't_conv'), str(z), str(TEMPLATE), str(cm)], capture_output=True, text=True)
        py_ok = 'DONE' in py.stdout; c_ok = cc.stdout.startswith('OK')
        print(f'--- {name}: python={"ok" if py_ok else "REFUSED"} c={"ok" if c_ok else "REFUSED"}')
        if not py_ok: print('   python says:', [l for l in py.stdout.splitlines() if 'FAILED' in l or 'ERROR' in l][:1])
        if not c_ok: print('   c says:', cc.stdout.strip()[:200])
        if py_ok != c_ok: fails += 1; print('   MISMATCH in accept/reject'); continue
        if not py_ok: continue
        pf = parse(next((usb / 'songs').glob('*.modsong'))); cf = parse(cm)
        ps = L.decode(pf['library.bin'])[0]; cs = L.decode(cf['library.bin'])[0]
        for k in ('title', 'author', 'bpm', 'mask', 'stats', 'environment', 'presentation', 'modes'):
            if ps.get(k) != cs.get(k): fails += 1; print('   library differs', k, ps.get(k), cs.get(k))
        if abs(ps['duration'] - cs['duration']) > 0.01: fails += 1; print('   duration', ps['duration'], cs['duration'])
        mp, mc = maps_of(pf[ps['id'] + '.bundle']), maps_of(cf[cs['id'] + '.bundle'])
        if set(mp) != set(mc): fails += 1; print('   difficulty sets differ', set(mp), set(mc))
        for k in mp:
            if k in mc and mp[k] != mc[k] and k[0] in ('90Degree', '360Degree') and same_native(mp[k], mc[k], 120.0): print('   rotating map equal after normalising (PC keeps raw V3, console bakes the tempo)'); continue
            if k in mc and mp[k] != mc[k]:
                fails += 1; print('   map differs', k)
                for i, nm in enumerate(('beatmap', 'lightshow')):
                    for kk in mp[k][i]:
                        if mp[k][i][kk] != mc[k][i].get(kk): print('     ', nm, kk, str(mp[k][i][kk])[:120], '|', str(mc[k][i].get(kk))[:120])
        a, b = pf[ps['id'] + '-score-source.bin'], cf[cs['id'] + '-score-source.bin']
        if a[-48:-8] != b[-48:-8]: fails += 1; print('   score hash differs')
    print('FAILURES:', fails); sys.exit(1 if fails else 0)
main()
