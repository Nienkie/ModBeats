"""PS4 side: a BeatSaver zip on the USB drive is converted and imported by the console code (host build)."""
import json, os, shutil, subprocess, sys
from pathlib import Path
HERE = Path(__file__).resolve().parent; ROOT = HERE.parent
sys.path.insert(0, str(ROOT / 'pc' / 'engine' / 'tools'))
from additive_library import decode
W = Path(sys.argv[1]).resolve(); ZIP = Path(sys.argv[2]); TEMPLATE = Path(sys.argv[3]); shutil.rmtree(W, ignore_errors=True)
data, sandbox, usb = W / 'data', W / 'sandbox', W / 'usbroot' / 'modbeats'
for d in (data / 'GoldHEN', sandbox / 'MODB00001_000', sandbox / 'NPXS20001_000', usb / 'songs'): d.mkdir(parents=True)
PRX = ROOT / 'plugin' / 'modbeats.prx'; AFR = data / 'GoldHEN' / 'AFR' / 'CUSA12878'; ASSET = 'Media/StreamingAssets/BeatmapLevelsData/100Bills'
def run(*a): 
    r = subprocess.run([str(HERE / 'test_core'), *a], capture_output=True, text=True, env=dict(os.environ, TEST_PROGRESS='1'))
    assert r.returncode == 0 and 'Sanitizer' not in r.stderr and 'runtime error' not in r.stderr, r.stderr[-1500:]
    return r.stdout.strip()
base = lambda c, *x: run(c, str(data), str(sandbox), str(usb), str(PRX), *x)
checks = 0
def ok(v, n=''):
    global checks; checks += 1; assert v, n
base('setup'); asset = AFR / 'game_data' / ASSET; asset.parent.mkdir(parents=True, exist_ok=True); asset.write_bytes(TEMPLATE.read_bytes())
(AFR / 'game_data_status.txt').write_text(ASSET + '\n'); ok(base('setup').startswith('3 '), 'setup ready')
shutil.copy(ZIP, usb / 'songs' / 'My Song.zip')
scanrows = lambda: [l for l in base('scan').splitlines() if not l.startswith('progress')]
rows = scanrows(); ok(rows[0].split('\t')[:2] == ['0', 'My Song.zip'], rows)
out = base('import', 'My Song.zip'); print(out)
ok(out.startswith('0 Added to Beat Saver') or out.startswith('0 Added'), out); ok('progress 100 ok' in out, out)
ok((usb / 'songs' / 'My Song.modsong').is_file(), 'converted file kept')
rows = scanrows(); ok(len(rows) == 1 and rows[0].split('\t')[:2] == ['1', 'My Song.modsong'], rows)
songs = decode((AFR / 'additive' / 'library.bin').read_bytes()); ok(len(songs) == 1 and songs[0]['title'])
sid = songs[0]['id']
ok((AFR / 'additive' / f'{sid}.bundle').stat().st_size == songs[0]['bytes'])
ok(base('media', sid, 'ic').startswith('7') or 'PNG' in base('media', sid, 'ic'), base('media', sid, 'ic'))
r = subprocess.run([str(HERE / 'plugin_lib'), str(AFR / 'additive' / 'library.bin')], capture_output=True, text=True); ok(r.stdout.strip() == 'OK 1', r.stdout + r.stderr)
ok(base('remove', sid).startswith('0 Removed')); 
# a broken zip must fail cleanly
(usb / 'songs' / 'Broken.zip').write_bytes(b'not a zip'); out = base('import', 'Broken.zip'); ok(out.startswith('-1') and 'valid zip' in out, out)
print('zip tests passed:', checks)
