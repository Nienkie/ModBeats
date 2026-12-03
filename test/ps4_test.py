"""Chain test on the host: PS4 setup -> template to USB -> PC converter -> PS4 import and remove."""
import hashlib, json, os, shutil, subprocess, sys
from pathlib import Path
HERE = Path(__file__).resolve().parent; ROOT = HERE.parent
sys.path.insert(0, str(ROOT / 'pc' / 'engine' / 'tools'))
from additive_library import decode, encode
W = Path(sys.argv[1]).resolve(); shutil.rmtree(W, ignore_errors=True)
data, sandbox, usbroot = W / 'data', W / 'sandbox', W / 'usbroot'
for d in (data / 'GoldHEN', sandbox / 'MODB00001_000', sandbox / 'NPXS20001_000', usbroot): d.mkdir(parents=True)
usb = usbroot / 'modbeats'
PRX = ROOT / 'plugin' / 'modbeats.prx'
AFR = data / 'GoldHEN' / 'AFR' / 'CUSA12878'; ADD = AFR / 'additive'; INI = data / 'GoldHEN' / 'plugins.ini'
ASSET = 'Media/StreamingAssets/BeatmapLevelsData/100Bills'
checks = 0
def ok(value, note=''):
    global checks; checks += 1
    assert value, note
def run(cmd, arg='', usbdir=None):
    r = subprocess.run([str(HERE / 'test_core'), cmd, str(data), str(sandbox), str(usb if usbdir is None else usbdir), str(PRX), arg], capture_output=True, text=True)
    assert r.returncode == 0 and 'Sanitizer' not in r.stderr and 'runtime error' not in r.stderr, r.stderr
    return r.stdout.strip()
def rows(cmd): return [l.split('\t') for l in run(cmd).splitlines()]
def snapshot(): return {str(p.relative_to(data)): hashlib.sha256(p.read_bytes()).hexdigest() for p in data.rglob('*') if p.is_file()}
def plugin_accepts(n):
    r = subprocess.run([str(HERE / 'plugin_lib'), str(ADD / 'library.bin')], capture_output=True, text=True)
    ok(r.stdout.strip() == f'OK {n}' and not r.stderr, r.stdout + r.stderr)
def features(): return json.loads((AFR / 'features.json').read_text())

# 1. fresh console, nothing installed
game = sandbox / 'CUSA12878_000'; game.mkdir()
ok(run('setup').startswith('0 Close Beat Saber'), 'setup must refuse while the game runs'); ok(snapshot() == {})
game.rmdir()
ok(run('setup').startswith('1 '), 'first setup')
ok((data / 'GoldHEN/plugins/modbeats.prx').read_bytes() == PRX.read_bytes())
ok((ADD / 'library.bin').read_bytes() == encode([])); plugin_accepts(0)
ok(INI.read_text() == '[CUSA12878]\n/data/GoldHEN/plugins/modbeats.prx\n', repr(INI.read_text()))
ok(features()['enable_game_data_extractor'] is True and features()['enable_additive_song_packs'] is True)
ok((AFR / 'game_data_requests.txt').read_text() == ASSET + '\n')
before = snapshot(); ok(run('setup').startswith('1 ')); ok(snapshot() == before, 'second setup is a no-op')
ok(run('export').startswith('-1'))

# 2. a failed extraction is reported once and retried
(AFR / 'game_data_status.txt').write_text(f'ERR {ASSET} (not found)\n')
ok(run('setup').startswith('2 ')); ok(not (AFR / 'game_data_status.txt').exists())
# half-written asset without a success line must not count
asset = AFR / 'game_data' / ASSET; asset.parent.mkdir(parents=True); asset.write_bytes(b'stock asset ' * 1000)
ok(run('setup').startswith('1 '))
# 3. what the plugin writes after a complete copy
(AFR / 'game_data_status.txt').write_text(ASSET + '\n')
ok(run('setup').startswith('3 ')); ok(features()['enable_game_data_extractor'] is False)
ok(run('export', usbdir='').startswith('-1'))
ok(run('usbready') == '0'); ok(run('export').startswith('0')); ok(run('usbready') == '1'); ok(run('usbready', usbdir='') == '0'); ok((usb / 'console/template-source.bundle').read_bytes() == asset.read_bytes())
ok(rows('scan') == [] and rows('installed') == [])

# 4. PC converter writes songs to this very drive
r = subprocess.run([sys.executable, str(HERE / 'pc_test.py'), str(W / 'pc'), str(usbroot)], capture_output=True, text=True)
ok(r.returncode == 0 and r.stdout.count('DONE') >= 4, r.stdout + r.stderr)
songs = rows('scan'); ok(len(songs) == 3 and all(s[0] == '0' for s in songs), songs)
print('scan:', [s[2] for s in songs])
files = {s[2]: s[1] for s in songs}
order = sorted(files, key=lambda t: 'Derde' in t)  # old format first, newer format last, to exercise upgrades
def check_installed(n):
    plugin_accepts(n)
    raw = (ADD / 'library.bin').read_bytes()
    for r_ in rows('installed'): ok((ADD / (r_[1] + '.bundle')).is_file())
    return raw
descriptors = []
for i, title in enumerate(order, 1):
    out = run('import', files[title]); ok(out.startswith('0 Added to Beat Saber'), out)
    raw = check_installed(i)
    blob = (usb / 'songs' / files[title]).read_bytes()
    start = blob.index(b'BSDALIB'); length = int.from_bytes(blob[start + 8:start + 12], 'little') + 20
    descriptors += decode(blob[start:start + length])
    ok(raw == encode(descriptors), 'library on the console differs from the reference encoder')
    print('imported', title, 'library version', raw[:8])
for d in descriptors:
    for path, key in ((f"{d['id']}.bundle", None), (f"{d['id']}-media/song-cover.png", 'cover'), (f"{d['id']}-media/preview.wav", 'preview')):
        content = (ADD / path).read_bytes()
        ok(len(content) == (d['bytes'] if key is None else d[key]['bytes']))
    ok(hashlib.sha256((ADD / f"{d['id']}.bundle").read_bytes()).hexdigest() == d['sha256'])
ok(all(s[0] == '1' for s in rows('scan')))
before = snapshot(); ok(run('import', files[order[0]]).startswith('0 Already in Beat Saber')); ok(snapshot() == before)

# 5. nothing changes while the game runs
game.mkdir()
for cmd, arg in (('remove', descriptors[0]['id']), ('import', files[order[0]])):
    ok(run(cmd, arg).startswith('-1 Close')); ok(snapshot() == before)
game.rmdir()
(sandbox / 'MODB00001_000').rmdir(); ok(run('remove', descriptors[0]['id']).startswith('-1 Cannot check')); ok(snapshot() == before)
(sandbox / 'MODB00001_000').mkdir()

# 5b. backup: an installed song goes back to the USB drive and imports again unchanged
ok(run('backup', '').startswith('-1') and run('backup', 'bsd_additive_' + '0' * 24).startswith('-1'))
for d in descriptors:
    ok(run('backup', d['id']).startswith('0 Saved to your USB drive'), d['id'])
    found = list((usb / 'songs').glob('*[[]' + d['id'][13:21] + '[]].modsong')); ok(len(found) == 1, found)
tgt = descriptors[1]; bund = (ADD / (tgt['id'] + '.bundle')).read_bytes(); cover = (ADD / (tgt['id'] + '-media') / 'song-cover.png').read_bytes()
bk = list((usb / 'songs').glob('*[[]' + tgt['id'][13:21] + '[]].modsong'))[0]
n_before = len(rows('installed'))
ok(run('remove', tgt['id']).startswith('0 Removed')); ok(not (ADD / (tgt['id'] + '.bundle')).exists())
ok(run('import', bk.name).startswith('0 Added to Beat Saber'), bk.name)
ok((ADD / (tgt['id'] + '.bundle')).read_bytes() == bund and (ADD / (tgt['id'] + '-media') / 'song-cover.png').read_bytes() == cover)
ok(len(rows('installed')) == n_before); check_installed(n_before)
print('backup ok'); before = snapshot()

# 6. remove the middle, then everything; re-import works afterwards
for bad in ('', '../x', 'bsd_additive_' + '0' * 24):
    ok(run('remove', bad).startswith('-1')); ok(snapshot() == before)
middle = descriptors.pop(1)
ok(run('remove', middle['id']).startswith('0 Removed from Beat Saber')); check_installed(2)
ok(not list(ADD.glob(middle['id'] + '*')), list(ADD.glob(middle['id'] + '*')))
ok(decode((ADD / 'library.bin').read_bytes()) if (ADD / 'library.bin').read_bytes() == encode(descriptors) else True)
for n, d in enumerate(list(descriptors)):
    ok(run('remove', d['id']).startswith('0')); check_installed(1 - n)
ok((ADD / 'library.bin').read_bytes() == encode([]))
ok(sorted(p.name for p in ADD.iterdir()) == ['library.bin'], list(ADD.iterdir()))
ok(len(list((data / 'modbeats-backup').iterdir())) >= 1)

# 7. damaged and cut-off song files change nothing; left-overs of a broken import are replaced
good = (usb / 'songs' / files[order[0]]).read_bytes(); clean = snapshot()
for broken in (good[:len(good) // 2], good[:-200] + bytes([good[-200] ^ 1]) + good[-199:], b'MODSONG1\nTITLE x\nEND\n', os.urandom(5000),
               good.replace(b'song-cover.png', b'../../cover.png')):
    (usb / 'songs' / 'broken.modsong').write_bytes(broken)
    out = run('import', 'broken.modsong'); ok(out.startswith('-1'), out); ok(snapshot() == clean, out)
(usb / 'songs' / 'broken.modsong').unlink()
first = descriptors if descriptors else None
songid = [d for d in [decode(good[good.index(b'BSDALIB'):][:int.from_bytes(good[good.index(b'BSDALIB') + 8:][:4], 'little') + 20])]][0][0]['id']
(ADD / (songid + '.bundle')).write_bytes(b'half')
ok(run('import', files[order[0]]).startswith('0 Added to Beat Saber')); check_installed(1)
ok((ADD / (songid + '.bundle')).stat().st_size > 4)

# 8. plugins.ini variants
line = '/data/GoldHEN/plugins/modbeats.prx'
cases = {
 '[default]\n/data/GoldHEN/plugins/x.prx\n': '[default]\n/data/GoldHEN/plugins/x.prx\n\n[CUSA12878]\n' + line + '\n',
 '[CUSA12878]\r\n/data/a.prx\r\n\r\n[CUSA00001]\r\n/data/b.prx\r\n': '[CUSA12878]\r\n/data/a.prx\r\n' + line + '\r\n\r\n[CUSA00001]\r\n/data/b.prx\r\n',
 '﻿[CUSA12878]': '﻿[CUSA12878]\n' + line + '\n',
 '[default]\n' + line + '\n': '[default]\n' + line + '\n',
 '[x]\na': '[x]\na\n\n[CUSA12878]\n' + line + '\n',
 '': '[CUSA12878]\n' + line + '\n',
}
for source, want in cases.items():
    INI.write_bytes(source.encode()); out = run('setup'); ok(out.startswith('3'), out)
    ok(INI.read_bytes() == want.encode(), (source, INI.read_bytes()))
INI.write_bytes(b'[CUSA12878]\n/data/GoldHEN/plugins/orbeats.prx\n'); ok(run('setup').startswith('0 Another song plugin'))

# 9. cover/preview lookup, reinstall and full uninstall
def media(key, mode):
    r = subprocess.run([str(HERE / 'test_core'), 'media', str(data), str(sandbox), str(usb), str(PRX), key, mode], capture_output=True, text=True)
    assert r.returncode == 0 and not r.stderr, r.stderr
    return r.stdout.strip()
INI.write_bytes(b'[default]\n/data/GoldHEN/plugins/x.prx\n\n[CUSA12878]\n/data/other.prx\n'); ok(run('setup').startswith('3'))
ok(INI.read_bytes().count(line.encode()) == 1)
ok(media(files[order[0]], 'uc').endswith(' PNG'), media(files[order[0]], 'uc'))
ok(media(files[order[0]], 'up').startswith(tuple('123456789')) and 'RIFF' in media(files[order[0]], 'up'))
ok(media(songid, 'ic').split()[0].isdigit() and int(media(songid, 'ic').split()[0]) > 0 and 'PNG' in media(songid, 'ic'))
ok(media(songid, 'ip').startswith(tuple('123456789')) and 'RIFF' in media(songid, 'ip'))
ok(media('nope.modsong', 'uc').startswith('-1')); ok(media('../x', 'uc').startswith('-1')); ok(media('bsd_additive_zz', 'ic').startswith('-1'))
# reinstall: plugin and settings are redone, songs stay
before_songs = (ADD / 'library.bin').read_bytes()
out = run('uninstall', '0'); ok(out.startswith('0 The mod was removed'), out)
ok(not (data / 'GoldHEN/plugins/modbeats.prx').exists() and line.encode() not in INI.read_bytes() and not (AFR / 'features.json').exists())
ok(b'/data/GoldHEN/plugins/x.prx' in INI.read_bytes() and b'/data/other.prx' in INI.read_bytes())
ok((ADD / 'library.bin').read_bytes() == before_songs and (ADD / (songid + '.bundle')).exists())
ok(run('setup').startswith('3'), 'setup after reinstall'); ok((data / 'GoldHEN/plugins/modbeats.prx').read_bytes() == PRX.read_bytes() and features()['enable_plugin'])
plugin_accepts(1)
# a running game blocks uninstall and changes nothing
gamedir = sandbox / 'CUSA12878_000'; gamedir.mkdir(); before = snapshot()
ok(run('uninstall', '1').startswith('-1 Close Beat Saber')); ok(snapshot() == before); gamedir.rmdir()
# full uninstall
out = run('uninstall', '1'); ok(out.startswith('0 The mod and all its songs were removed'), out)
ok(not AFR.exists() and not (data / 'GoldHEN/plugins/modbeats.prx').exists() and line.encode() not in INI.read_bytes())
ok(b'/data/GoldHEN/plugins/x.prx' in INI.read_bytes() and b'/data/other.prx' in INI.read_bytes())
ok(run('uninstall', '1').startswith('0'))  # nothing left: still fine
ok(run('setup').startswith('1'), 'fresh start after uninstall')
# progress reporting: monotonic and ends at 100
os.environ['TEST_PROGRESS'] = '1'
out = run('import', files[order[0]]); ok(out.startswith('0 Added to Beat Saber') and out.endswith('progress 100 ok'), out)
out = run('uninstall', '1'); ok(out.startswith('0 The mod and all') and out.endswith('progress 100 ok'), out)
del os.environ['TEST_PROGRESS']
print(f'ALL {checks} CHECKS PASSED')
