"""PS4 side BeatSaver: search parsing, download, hash check and install, against a fake API (host build)."""
import hashlib, json, os, re, shutil, subprocess, sys, zipfile
from pathlib import Path
HERE = Path(__file__).resolve().parent; ROOT = HERE.parent
W = Path(sys.argv[1]).resolve(); ZIP = Path(sys.argv[2]); TEMPLATE = Path(sys.argv[3]); shutil.rmtree(W, ignore_errors=True)
data, sandbox, usb, stub = W / 'data', W / 'sandbox', W / 'usbroot' / 'modbeats', W / 'stub'
for d in (data / 'GoldHEN', sandbox / 'MODB00001_000', sandbox / 'NPXS20001_000', usb / 'songs', stub): d.mkdir(parents=True)
PRX = ROOT / 'plugin' / 'modbeats.prx'; AFR = data / 'GoldHEN' / 'AFR' / 'CUSA12878'; ASSET = 'Media/StreamingAssets/BeatmapLevelsData/100Bills'
env = dict(os.environ, MB_STUB_DIR=str(stub))
def core(*a):
    r = subprocess.run([str(HERE / 'test_core'), *a], capture_output=True, text=True); assert r.returncode == 0, r.stderr[-800:]; return r.stdout.strip()
def web(*a):
    r = subprocess.run([str(HERE / 'test_web'), str(data), str(sandbox), str(usb), *a], capture_output=True, text=True, env=env)
    assert r.returncode == 0 and 'Sanitizer' not in r.stderr and 'runtime error' not in r.stderr, r.stderr[-1500:]
    return r.stdout.strip().splitlines()
checks = 0
def ok(v, n=''):
    global checks; checks += 1; assert v, n
core('setup', str(data), str(sandbox), str(usb), str(PRX)); asset = AFR / 'game_data' / ASSET; asset.parent.mkdir(parents=True, exist_ok=True); asset.write_bytes(TEMPLATE.read_bytes())
(AFR / 'game_data_status.txt').write_text(ASSET + '\n'); ok(core('setup', str(data), str(sandbox), str(usb), str(PRX)).startswith('3 '))
def key(url): return re.sub(r'[^A-Za-z0-9]', '_', url)
z = zipfile.ZipFile(ZIP); info = z.read('Info.dat'); h = hashlib.sha1(info + z.read('ExpertStandard.dat')).hexdigest()
def doc(i, name, hash_, url, **kw):
    diff = {'characteristic': 'Standard', 'difficulty': 'Expert', 'ne': False, 'me': False, 'chroma': False}; diff.update(kw)
    return {'id': i, 'name': name, 'uploader': {'name': 'Mapper ' + i}, 'metadata': {'duration': 151, 'bpm': 128.4},
            'stats': {'score': 0.9731, 'upvotes': 120, 'downvotes': 3}, 'tags': ['dance', 'pop'], 'versions': [{'hash': hash_, 'downloadURL': url, 'diffs': [diff]}]}
good = 'https://r2cdn.beatsaver.com/' + h + '.zip'
docs = [doc('a1', 'Good Song', h, good), doc('b2', 'Needs Chroma', 'b' * 40, 'https://r2cdn.beatsaver.com/b.zip', chroma=True),
        doc('c3', 'Wrong Hash', 'c' * 40, 'https://r2cdn.beatsaver.com/c.zip'), doc('d4', 'Evil Host', h, 'https://evil.example.com/x.zip'),
        {'id': 'zz', 'name': 'No version', 'versions': []}]
(stub / key('https://api.test/search/text/0?q=&sortOrder=Rating')).write_text(json.dumps({'docs': docs, 'info': {'total': 5, 'pages': 3}}))
(stub / key('https://api.test/search/text/1?q=caf%C3%A9%20%26%20x&sortOrder=Relevance')).write_text(json.dumps({'docs': docs[:1]}))
(stub / key(good)).write_bytes(ZIP.read_bytes()); (stub / key('https://r2cdn.beatsaver.com/c.zip')).write_bytes(ZIP.read_bytes())
rows = web('search', '', '1', '0'); ok(rows[0] == '3 3', rows)
ok(rows[1].split('|') == ['a1', 'Good Song', 'Mapper a1', '97', '151', '128', '', 'Expert'], rows[1])
ok(rows[2].split('|')[6] == 'Chroma', rows[2]); ok(len(rows) == 4, rows)   # evil host and the map without a version are dropped
rows = web('search', 'café & x', '0', '1'); ok(rows[0] == '1 2' and rows[1].startswith('a1|'), rows)   # query is percent-encoded; page count guessed without info
ok(web('search', 'nothing', '1', '0')[0].startswith('ERR'), 'missing answer is an error, not a crash')
out = web('install', '', '1', '0', '0')[0]; print(out); ok(out.startswith('0 Added'), out)
ok((usb / 'songs' / 'a1.modsong').is_file() and (usb / 'songs' / 'a1.zip').is_file())
out = web('install', '', '1', '0', '2')[0]; print(out); ok(out.startswith('-1') and 'hash mismatch' in out, out)
ok(not (usb / 'songs' / 'c3.modsong').exists() and len(list((AFR / 'additive').glob('*.bundle'))) == 1, 'a rejected song adds nothing')
ok(not list((usb / 'songs').glob('*.part')), 'no partial files left')
# ---- add by key / link (the PC app's paste-a-link) ----
def parse(text): return web('parse', text, '0')[0].split()
ok(parse('2a4f1') == ['1', '0', '2a4f1'], parse('2a4f1'))
ok(parse('!bsr 2A4F1, https://beatsaver.com/maps/ab12/ beatsaver://c3d4; www.beatsaver.com/maps/ab12?x=1 junk') == ['3', '1', '2a4f1', 'ab12', 'c3d4'], parse('x'))
ok(parse('') == ['0', '0'] and parse('https://evil.example.com/maps/ab12')[:2] == ['0', '1'] and parse('1234567890123')[:2] == ['0', '1'])
(stub / key('https://api.test/maps/id/a1')).write_text(json.dumps(docs[0])); (stub / key('https://api.test/maps/id/b2')).write_text(json.dumps(docs[1]))
(stub / key('https://api.test/maps/id/zz')).write_text(json.dumps(docs[4]))
ok(web('bykey', 'a1', '0')[0] == 'a1|Good Song||' + h, web('bykey', 'a1', '0'))
ok(web('bykey', 'b2', '0')[0].split('|')[2] == 'Chroma')
ok(web('bykey', 'zz', '0')[0].startswith('ERR') and 'downloadable' in web('bykey', 'zz', '0')[0], web('bykey', 'zz', '0'))
ok(web('bykey', 'ffff', '0')[0].startswith('ERR') and 'does not exist' in web('bykey', 'ffff', '0')[0], web('bykey', 'ffff', '0'))
# ---- search that finds "artist song" even when the API wants the words in one field ----
def mdoc(i, name, song, artist, mapper):
    d = doc(i, name, h, good); d['metadata'].update({'songName': song, 'songAuthorName': artist, 'levelAuthorName': mapper}); d['uploader']['name'] = mapper; return d
s1, s2, s3 = mdoc('11', 'Blue Hour Remix', 'Blue Hour', 'Some Artist', 'mapa'), mdoc('12', 'Other Tune', 'Other Tune', 'Some Artist', 'mapb'), mdoc('13', 'Blue Moon', 'Blue Moon', 'Else', 'mapc')
def sq(q, docs_): (stub / key('https://api.test/search/text/0?q=' + q + '&sortOrder=Relevance')).write_text(json.dumps({'docs': docs_}))
sq('Some%20Artist%20-%20Blue%20Hour', [])
sq('artist', [s1, s2]); sq('some', [s1, s2]); sq('blue', [s3, s1]); sq('hour', [s1])
rows = web('search', 'Some Artist - Blue Hour', '0', '0'); print(rows)
ok(rows[0].startswith('1 ') or rows[0].startswith('2 '), rows); ok(rows[1].startswith('11|'), rows)   # matches all words, found via the single-word searches
sq('zzzz%20yyyy', []); sq('zzzz', []); sq('yyyy', [])
ok(web('search', 'zzzz yyyy', '0', '0')[0].startswith('0 '), 'nothing found stays nothing')
sq('blue', [s3, s1]); sq('blue%20hour', [s3, s1])
rows = web('search', 'blue hour', '0', '0'); ok(rows[1].startswith('13|') and rows[2].startswith('11|'), rows)   # what BeatSaver found stays in BeatSaver's order
# ---- covers: JPEG decode, square crop, only BeatSaver hosts ----
from PIL import Image
im = Image.new('RGB', (400, 300), (255, 0, 0)); im.paste((0, 0, 255), (200, 0, 400, 300)); im.save(W / 'cover.jpg', quality=95)
cdoc = doc('e5', 'With Cover', h, good); cdoc['versions'][0]['coverURL'] = 'https://eu.cdn.beatsaver.com/' + h + '.jpg'
cdoc2 = doc('f6', 'Evil Cover', h, good); cdoc2['versions'][0]['coverURL'] = 'https://evil.example.com/x.jpg'
(stub / key('https://api.test/maps/id/e5')).write_text(json.dumps(cdoc)); (stub / key('https://api.test/maps/id/f6')).write_text(json.dumps(cdoc2))
(stub / key('https://eu.cdn.beatsaver.com/' + h + '.jpg')).write_bytes((W / 'cover.jpg').read_bytes())
r = web('cover', 'e5', '0')[0]; print(r); a, b = r.split()[1:3]
ok(r.startswith('url=https://eu.cdn.beatsaver.com/') and int(a, 16) >> 16 > 200 and int(b, 16) & 255 > 200, r)   # centre crop: left red, right blue
ok('ERR' in web('cover', 'f6', '0')[0] and 'url= ' in web('cover', 'f6', '0')[0], 'cover from a foreign host is ignored')
(stub / key('https://eu.cdn.beatsaver.com/' + h + '.jpg')).write_bytes(b'not an image at all, really not')
ok('ERR' in web('cover', 'e5', '0')[0], 'garbage is not a cover')
# ---- details of installed songs, and lookup by hash ----
(stub / key('https://api.test/maps/hash/' + h)).write_text(json.dumps(docs[0]))
r = web('byhash', h, '0')[0]; ok(r == 'a1|Mapper a1||97|120|3|dance, pop', r)
ok(web('byhash', 'z' * 40, '0')[0].startswith('ERR'), 'bad hash')
d = core('details', str(data), str(sandbox), str(usb), str(PRX)).splitlines()
print(d); ok(len(d) == 1 and d[0].split('|')[2] == h, d)
f = d[0].split('|'); ok(int(f[3]) > 0 and int(f[4]) > 0 and int(f[5]) & 8 and int(f[7]) > 0, f)   # bpm, length, Expert in the mask, notes counted
print('web tests passed:', checks)
