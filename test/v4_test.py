#!/usr/bin/env python3
"""On-console converter: Info v4 / v4 beatmaps and the relaxed map rules (C converter vs expectations).
Usage: v4_test.py <template> ; run with the UnityPy venv python from the repo root."""
import gzip, hashlib, json, os, subprocess, sys, tempfile, zipfile
from pathlib import Path
import UnityPy
ROOT = Path(__file__).resolve().parents[1]; TEMPLATE = Path(sys.argv[1])
sys.path.insert(0, str(ROOT / 'pc' / 'engine' / 'tools'))
import additive_library as L
W = Path(tempfile.mkdtemp()); checks = 0
def ok(v, m=''):
    global checks; checks += 1
    if not v: raise AssertionError(m)
def audio_files(tmp, rate=48000, seconds=40):
    subprocess.run(['ffmpeg', '-nostdin', '-v', 'error', '-y', '-f', 'lavfi', '-i', f'sine=f=330:d={seconds}', '-ac', '2', '-ar', str(rate), '-c:a', 'libvorbis', str(tmp / 'song.egg.ogg')], check=True)
    subprocess.run(['ffmpeg', '-nostdin', '-v', 'error', '-y', '-f', 'lavfi', '-i', 'testsrc=s=640x480:d=1', '-frames:v', '1', str(tmp / 'cover.png')], check=True)
tmp = W / 'media'; tmp.mkdir(); audio_files(tmp)
def zipit(name, files):
    p = W / (name + '.zip')
    with zipfile.ZipFile(p, 'w', zipfile.ZIP_DEFLATED) as z:
        z.write(tmp / 'song.egg.ogg', 'song.egg'); z.write(tmp / 'cover.png', 'cover.png')
        for k, v in files.items(): z.writestr(k, v if isinstance(v, (bytes, str)) else json.dumps(v))
    return p
def convert(p):
    out = W / (p.stem + '.modsong'); r = subprocess.run([str(ROOT / 'conv' / 't_conv'), str(p), str(TEMPLATE), str(out)], capture_output=True, text=True, env=dict(os.environ, ASAN_OPTIONS='detect_leaks=0'))
    assert 'Sanitizer' not in r.stderr and 'runtime error' not in r.stderr, r.stderr[-1500:]
    return (out if r.stdout.startswith('OK') else None), r.stdout.strip()
def parse(path):
    d = open(path, 'rb').read(); p = d.index(b'\n') + 1; p = d.index(b'\n', p) + 1; files = {}
    while d[p:p+4] == b'FILE':
        e = d.index(b'\n', p); _, n, h, name = d[p:e].decode().split(' ', 3); n = int(n); files[name] = d[e+1:e+1+n]; p = e + 1 + n
    return files
def maps_of(bundle):
    e = UnityPy.load(bundle); bd = next(iter(e.files.values())); cab = [v for v in bd.files.values() if hasattr(v, 'objects')][0]
    lev = [o for o in cab.objects.values() if o.class_id == 114][0].read_typetree()
    def data(pid): return json.loads(gzip.decompress(cab.objects[pid].read_typetree()['m_Script'].encode('utf-8', 'surrogateescape')))
    out = {}
    for s in lev['_difficultyBeatmapSets']:
        for d in s['_difficultyBeatmaps']:
            out[(s['_beatmapCharacteristicSerializedName'], d['_difficulty'])] = (data(d['_beatmapAsset']['m_PathID']), data(d['_lightshowAsset']['m_PathID']))
    return out
def load(path):
    f = parse(path); lib = L.decode(f['library.bin'])[0]; return f, lib, maps_of(f[lib['id'] + '.bundle'])

SAMPLES = 40 * 48000
AUDIO = {'version': '4.0.0', 'songChecksum': '', 'songSampleCount': SAMPLES, 'songFrequency': 48000, 'bpmData': [{'si': 0, 'ei': SAMPLES, 'sb': 0.0, 'eb': 80.0}], 'lufsData': []}
def info4(diffs, env=('DefaultEnvironment',), preview=(12, 8)):
    return {'version': '4.0.0', 'song': {'title': 'Café V4 ☃', 'subTitle': '', 'author': 'Tester'},
            'audio': {'songFilename': 'song.egg', 'songDuration': 40, 'audioDataFilename': 'BPMInfo.dat', 'bpm': 120, 'lufs': -12, 'previewStartTime': preview[0], 'previewDuration': preview[1]},
            'songPreviewFilename': 'song.egg', 'coverImageFilename': 'cover.png', 'environmentNames': list(env), 'colorSchemes': [],
            'difficultyBeatmaps': [{'characteristic': c, 'difficulty': d, 'beatmapAuthors': {'mappers': ['Me'], 'lighters': []}, 'environmentNameIdx': 0, 'beatmapColorSchemeIdx': 0,
                                    'noteJumpMovementSpeed': njs, 'noteJumpStartBeatOffset': 0, 'lightshowDataFilename': d + c + 'Light.dat', 'beatmapDataFilename': d + c + '.dat'} for c, d, njs in diffs]}
def info2(diffs, env='DefaultEnvironment'):
    return {'_version': '2.1.0', '_songName': 'Café V4 ☃', '_songSubName': '', '_songAuthorName': 'Tester', '_levelAuthorName': 'Me', '_beatsPerMinute': 120, '_songTimeOffset': 0,
            '_previewStartTime': 12, '_previewDuration': 8, '_songFilename': 'song.egg', '_coverImageFilename': 'cover.png', '_environmentName': env,
            '_difficultyBeatmapSets': [{'_beatmapCharacteristicName': 'Standard', '_difficultyBeatmaps': [{'_difficulty': d, '_difficultyRank': 7, '_beatmapFilename': d + 'Standard.dat', '_noteJumpMovementSpeed': njs, '_noteJumpStartBeatOffset': 0} for c, d, njs in diffs]}]}
# the same song as v4 files and as v3 files
NOTES = [(4 + i * 0.5, i % 4, (i // 4) % 3, i % 2, (i * 3) % 9) for i in range(60)]
def v4chart():
    rows = sorted({n[1:] for n in NOTES}); idx = {r: i for i, r in enumerate(rows)}
    return {'version': '4.0.0',
            'colorNotes': [{'b': n[0], 'i': idx[n[1:]]} for n in NOTES], 'colorNotesData': [{'x': r[0], 'y': r[1], 'c': r[2], 'd': r[3]} for r in rows],
            'bombNotes': [{'b': 5.5, 'i': 0}], 'bombNotesData': [{'x': 1, 'y': 1}],
            'obstacles': [{'b': 10, 'i': 0}, {'b': 14, 'i': 1}], 'obstaclesData': [{'x': 1, 'y': 0, 'd': 2, 'w': 1, 'h': 5}, {'x': 0, 'y': 2, 'd': 1.5, 'w': 2, 'h': 3}],
            'arcs': [{'hb': 20, 'tb': 22, 'hi': 0, 'ti': 1, 'ai': 0}], 'arcsData': [{'m': 1, 'tm': 1, 'a': 0}],
            'chains': [{'hb': 24, 'tb': 25, 'i': 0, 'ci': 0}], 'chainsData': [{'tx': 2, 'ty': 1, 'c': 3, 's': 0.5}]}
def v4light():
    return {'version': '4.0.0', 'basicEvents': [{'b': 4, 'i': 0}, {'b': 5, 'i': 1}], 'basicEventsData': [{'t': 1, 'i': 3, 'f': 1}, {'t': 2, 'i': 5, 'f': 0.5}],
            'colorBoostEvents': [{'b': 8, 'i': 0}, {'b': 16, 'i': 1}], 'colorBoostEventsData': [{'b': 1}, {'b': 0}],
            'eventBoxGroups': [{'b': 6, 'g': 1, 't': 1, 'e': []}], 'basicEventTypesWithKeywords': {'d': []}, 'useNormalEventsAsCompatibleEvents': False}
def v3equiv():
    rows = sorted({n[1:] for n in NOTES})
    return {'version': '3.2.0', 'bpmEvents': [], 'rotationEvents': [], 'colorNotes': [{'b': n[0], 'x': n[1], 'y': n[2], 'c': n[3], 'd': n[4], 'a': 0} for n in NOTES],
            'bombNotes': [{'b': 5.5, 'x': 1, 'y': 1}], 'obstacles': [{'b': 10, 'x': 1, 'y': 0, 'd': 2, 'w': 1, 'h': 5}, {'b': 14, 'x': 0, 'y': 2, 'd': 1.5, 'w': 2, 'h': 3}],
            'sliders': [{'b': 20, 'c': NOTES[0][3] if False else sorted({n[1:] for n in NOTES})[0][2], 'x': rows[0][0], 'y': rows[0][1], 'd': rows[0][3], 'mu': 1, 'tb': 22, 'tx': rows[1][0], 'ty': rows[1][1], 'tc': rows[1][3], 'tmu': 1, 'm': 0}],
            'burstSliders': [{'b': 24, 'x': rows[0][0], 'y': rows[0][1], 'c': rows[0][2], 'd': rows[0][3], 'tb': 25, 'tx': 2, 'ty': 1, 'sc': 3, 's': 0.5}],
            'waypoints': [], 'basicBeatmapEvents': [{'b': 4, 'et': 1, 'i': 3, 'f': 1}, {'b': 5, 'et': 2, 'i': 5, 'f': 0.5}],
            'colorBoostBeatmapEvents': [{'b': 8, 'o': True}, {'b': 16, 'o': False}], 'lightColorEventBoxGroups': [], 'lightRotationEventBoxGroups': [], 'lightTranslationEventBoxGroups': [], 'vfxEventBoxGroups': [],
            'basicEventTypesWithKeywords': {'d': []}, 'useNormalEventsAsCompatibleEvents': False}

# ---- 1. v4 zip gives the same playable map as the equivalent v3 zip, and the BeatSaver hash covers the v4 files ----
files4 = {'Info.dat': info4([('Standard', 'Expert', 16)]), 'BPMInfo.dat': AUDIO, 'ExpertStandard.dat': v4chart(), 'ExpertStandardLight.dat': v4light()}
z4 = zipit('v4', files4); z3 = zipit('v3', {'Info.dat': info2([('Standard', 'Expert', 16)]), 'ExpertStandard.dat': v3equiv()})
o4, msg4 = convert(z4); o3, msg3 = convert(z3); print(msg4); print(msg3)
ok(o4 and o3, (msg4, msg3))
f4, lib4, m4 = load(o4); f3, lib3, m3 = load(o3)
ok(set(m4) == set(m3) == {('Standard', 3)} or len(m4) == len(m3) == 1, (set(m4), set(m3)))
b4, b3 = next(iter(m4.values()))[0], next(iter(m3.values()))[0]
for k in ('colorNotes', 'bombNotes', 'obstacles', 'sliders', 'burstSliders', 'basicBeatmapEvents', 'colorBoostBeatmapEvents'):
    ok(b4[k] == b3[k], (k, str(b4[k])[:200], str(b3[k])[:200]))
ok(len(b4['burstSliders']) == 1 and len(b4['sliders']) == 1)
ok(lib4['title'] == 'Café V4 ☃' and lib4['stats'] == lib3['stats'] and lib4['stats'][3][0] == 60 + 2, lib4['stats'])
ok(abs(lib4['duration'] - 40) < 0.05 and lib4['bpm'] == 120)
want = hashlib.sha1(json.dumps(files4['Info.dat']).encode() + json.dumps(AUDIO).encode() + json.dumps(files4['ExpertStandard.dat']).encode() + json.dumps(files4['ExpertStandardLight.dat']).encode()).hexdigest()
ok(f4[lib4['id'] + '-score-source.bin'][-49:-9].decode() == want, 'v4 BeatSaver hash')
print('v4 matches v3; stats', lib4['stats'])

# ---- 2. variable tempo from the audio data ----
aud = dict(AUDIO, bpmData=[{'si': 0, 'ei': SAMPLES // 2, 'sb': 0.0, 'eb': 40.0}, {'si': SAMPLES // 2, 'ei': SAMPLES, 'sb': 40.0, 'eb': 100.0}])   # 120 BPM, then 180 BPM
ch = {'version': '4.0.0', 'colorNotes': [{'b': 10, 'i': 0}, {'b': 50, 'i': 0}], 'colorNotesData': [{'x': 1, 'y': 1, 'c': 0, 'd': 1}]}
z = zipit('v4tempo', {'Info.dat': info4([('Standard', 'Hard', 12)]), 'BPMInfo.dat': aud, 'HardStandard.dat': ch, 'HardStandardLight.dat': {'version': '4.0.0'}})
o, msg = convert(z); ok(o, msg); _, _, m = load(o); bm = next(iter(m.values()))[0]
t = [round(n['b'], 3) for n in bm['colorNotes']]; ok(abs(t[0] - 10) < 1e-3 and abs(t[1] - (40 + 10 * 120 / 180)) < 1e-3, t)   # beats are re-expressed at the constant 120 BPM
print('tempo ok', t)

# ---- 3. relaxed rules: nothing playable is refused for being unusual ----
def v3(**kw):
    d = v3equiv(); d.update(kw); return d
odd = v3(obstacles=[{'b': 10, 'x': 1, 'y': 0, 'd': 200, 'w': 1, 'h': 5},          # lasts past the song end
                    {'b': 12, 'x': -1, 'y': 0, 'd': 2, 'w': 6, 'h': 5},            # wider than 4
                    {'b': 14, 'x': 0, 'y': 4, 'd': 2, 'w': 1, 'h': 1},             # above the supported layers
                    {'b': 500, 'x': 0, 'y': 0, 'd': 1, 'w': 1, 'h': 1}],           # starts after the end
         colorNotes=v3equiv()['colorNotes'] + [{'b': 900, 'x': 0, 'y': 0, 'c': 0, 'd': 1, 'a': 0}],
         basicBeatmapEvents=[{'b': 4, 'et': 1, 'i': 3, 'f': 1}, {'b': 5, 'et': 40, 'i': 1, 'f': 1}],
         lightColorEventBoxGroups=[{'b': 8, 'g': 1, 'e': [{'f': {'f': 1, 'p': 1, 't': 0, 'r': 0, 'c': 1, 'n': 0, 's': 0, 'l': 0, 'd': 1}, 'w': 0.5, 'd': 1, 'r': 0.2, 't': 1, 'b': 0, 'i': 0, 'e': [{'b': 0, 'i': 0, 'c': 1, 's': 1, 'f': 1, 'sb': 0, 'sf': 0}]}]}],
         lightTranslationEventBoxGroups=[{'b': 1}], waypoints=[{'b': 3, 'x': 1, 'y': 1, 'o': 1}],
         _fxEventsCollection={'_fl': [{'b': 1, 'p': 0, 'v': 1, 'i': 0}], '_il': []}, fooBar=1, customData={'bookmarks': [], 'something': 1}, vfxEventBoxGroups=[{'b': 2}])
odd['colorNotes'][0]['customData'] = {}
z = zipit('odd', {'Info.dat': info2([('Standard', 'Expert', 16)], env='DefaultEnvironment'), 'ExpertStandard.dat': odd})
o, msg = convert(z); print(msg); ok(o, msg); f, lib, m = load(o); bm = next(iter(m.values()))[0]
ob = bm['obstacles']; ok([(w['x'], w['w']) for w in ob] == [(1, 1), (-1, 4), (3, 2)], ob)   # 6-wide wall became two walls; the y=4 and late walls are gone
ok(all(w['b'] + w['d'] <= 80 + 1e-6 for w in ob) and ob[0]['d'] == 70, ob[0])
ok(len(bm['colorNotes']) == 60 and len(bm['basicBeatmapEvents']) == 1 and not bm['lightColorEventBoxGroups'], (len(bm['colorNotes']), bm['basicBeatmapEvents']))
ok(all(k in bm for k in ('burstSliders', 'sliders')))
print('relaxed ok')
modded = v3(); modded['colorNotes'][0]['customData'] = {'coordinates': [1, 1]}
o, msg = convert(zipit('modnote', {'Info.dat': info2([('Standard', 'Expert', 16)]), 'ExpertStandard.dat': modded})); ok(o is None and 'mods' in msg, msg)

# ---- 4. rotating maps (90/360) like the PC converter ----
def info2c(char, diffs, env='DefaultEnvironment'):
    i = info2(diffs, env); i['_difficultyBeatmapSets'][0]['_beatmapCharacteristicName'] = char
    for d in i['_difficultyBeatmapSets'][0]['_difficultyBeatmaps']: d['_beatmapFilename'] = d['_difficulty'] + char + '.dat'
    return i
rot = v3equiv(); rot['rotationEvents'] = [{'b': 8, 'e': 0, 'r': 15}, {'b': 12, 'e': 1, 'r': -30}, {'b': 5000, 'e': 0, 'r': 15}]
o, msg = convert(zipit('rotstd', {'Info.dat': info2([('Standard', 'Expert', 16)]), 'ExpertStandard.dat': rot})); ok(o, msg)
f, lib, m = load(o); re_ = next(iter(m.values()))[0]['rotationEvents']
ok([(e['b'], e['e'], e['r']) for e in re_] == [(8, 0, 15), (12, 1, -30)], re_)   # the one after the end of the song is dropped
o, msg = convert(zipit('rot90', {'Info.dat': info2c('90Degree', [('90Degree', 'Expert', 16)]), 'Expert90Degree.dat': rot})); ok(o, msg)
f, lib, m = load(o); ok(list(lib['modes']) == ['90Degree'] and lib['modes']['90Degree']['mask'] == 8 and lib['modes']['90Degree']['stats'][3][0] == 62, lib.get('modes'))
ok(lib['mask'] == 0 and ('90Degree', 3) in m and len(m[('90Degree', 3)][0]['rotationEvents']) == 2, list(m))
# V2 rotation events (types 14 and 15) in a 360 set
v2 = {'_version': '2.0.0', '_notes': [{'_time': 4 + i, '_lineIndex': i % 4, '_lineLayer': 0, '_type': i % 2, '_cutDirection': 1} for i in range(20)], '_obstacles': [],
      '_events': [{'_time': 6, '_type': 15, '_value': 3}, {'_time': 9, '_type': 14, '_value': 5}, {'_time': 10, '_type': 1, '_value': 3}]}
o, msg = convert(zipit('rot360v2', {'Info.dat': info2c('360Degree', [('360Degree', 'Hard', 16)]), 'Hard360Degree.dat': v2})); ok(o, msg)
f, lib, m = load(o); bm = m[('360Degree', 2)][0]
ok([(e['b'], e['e'], e['r']) for e in bm['rotationEvents']] == [(6, 1, -15), (9, 0, 30)] and len(bm['basicBeatmapEvents']) == 1, bm['rotationEvents'])
o, msg = convert(zipit('rotstdv2', {'Info.dat': info2([('Standard', 'Expert', 16)]), 'ExpertStandard.dat': v2})); ok(o is None, msg)   # V2 rotation events in a Standard set stay refused
# several modes in one song
inf = info2([('Standard', 'Expert', 16)]); inf['_difficultyBeatmapSets'].append(info2c('360Degree', [('360Degree', 'Expert', 16)])['_difficultyBeatmapSets'][0])
o, msg = convert(zipit('multi', {'Info.dat': inf, 'ExpertStandard.dat': v3equiv(), 'Expert360Degree.dat': rot})); ok(o, msg)
f, lib, m = load(o); ok(lib['mask'] == 8 and list(lib['modes']) == ['360Degree'] and set(m) == {('Standard', 3), ('360Degree', 3)}, (lib['mask'], list(m)))
# v4 spawn rotations
c4 = v4chart(); c4['spawnRotations'] = [{'b': 8, 'i': 0}, {'b': 12, 'i': 1}]; c4['spawnRotationsData'] = [{'t': 0, 'r': 15}, {'t': 1, 'r': -30}]
for n_ in c4['colorNotes']: n_['r'] = 15
f = dict(files4); f['Info.dat'] = info4([('360Degree', 'Expert', 16)]); f['Expert360Degree.dat'] = c4; f['Expert360DegreeLight.dat'] = v4light()
o, msg = convert(zipit('deg360', f)); ok(o, msg)
f2, lib, m = load(o); ok([(e['b'], e['e'], e['r']) for e in m[('360Degree', 3)][0]['rotationEvents']] == [(8, 0, 15), (12, 1, -30)] and list(lib['modes']) == ['360Degree'], lib.get('modes'))
print('rotation ok')

# ---- 5. things that can never work are still refused with a clear reason ----
c4 = v4chart(); c4['njsEvents'] = [{'b': 4, 'i': 0}]
o, msg = convert(zipit('njs', dict(files4, **{'ExpertStandard.dat': c4}))); ok(o is None and 'note jump speed' in msg, msg)
c4 = v4chart(); c4['colorNotes'][0]['r'] = 15
o, msg = convert(zipit('r4', dict(files4, **{'ExpertStandard.dat': c4}))); ok(o is None and 'rotates objects' in msg, msg)
c4 = v4chart(); c4['colorNotes'][0]['customData'] = {'coordinates': [0, 1]}
o, msg = convert(zipit('ne4', dict(files4, **{'ExpertStandard.dat': c4}))); ok(o is None and 'mods' in msg, msg)
ver = json.loads(json.dumps(files4['Info.dat'])); ver['version'] = '9.0.0'
o, msg = convert(zipit('badver', dict(files4, **{'Info.dat': ver}))); ok(o is None, msg)
print('v4 tests passed:', checks)
