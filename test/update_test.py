"""GitHub update check against a fake API (host build)."""
import json, os, re, subprocess, sys, tempfile
from pathlib import Path
HERE = Path(__file__).resolve().parent; W = Path(tempfile.mkdtemp()); (W / 'stub').mkdir()
env = dict(os.environ, MB_STUB_DIR=str(W / 'stub'), ASAN_OPTIONS='detect_leaks=0')
def run(*a):
    r = subprocess.run([str(HERE / 'test_update'), *a], capture_output=True, text=True, env=env); assert 'Sanitizer' not in r.stderr and 'runtime error' not in r.stderr, r.stderr[-800:]; return r.stdout.strip()
def key(u): return re.sub(r'[^A-Za-z0-9]', '_', u)
n = 0
def ok(v, m=''):
    global n; n += 1; assert v, m
ok(run('ver', 'v0.08', '0.07 alpha') == '1' and run('ver', '0.07', '0.07 alpha') == '0' and run('ver', '0.06', '0.07 alpha') == '0' and run('ver', 'v1.2.1', '1.2') == '1' and run('ver', 'x', '0.1') == '0' and run('ver', '0.10', '0.9') == '1')
pkg = b'PKGDATA' * 1000
stable = {'tag_name': 'v1.06', 'assets': [{'name': 'ModBeats.pkg', 'browser_download_url': 'https://github.com/me/ModBeats/releases/download/v1.06/ModBeats.pkg', 'size': 5}]}
rel = {'tag_name': 'v0.08', 'draft': False, 'assets': [{'name': 'notes.txt', 'browser_download_url': 'https://github.com/me/ModBeats/releases/download/v0.08/notes.txt', 'size': 3},
       {'name': 'ModBeats-Alpha-0.08.pkg', 'browser_download_url': 'https://github.com/me/ModBeats/releases/download/v0.08/ModBeats-Alpha-0.08.pkg', 'size': len(pkg)}]}
(W / 'stub' / key('https://api.test/repos/me/ModBeats/releases?per_page=15')).write_text(json.dumps([stable, rel]))
(W / 'stub' / key('https://github.com/me/ModBeats/releases/download/v0.08/ModBeats-Alpha-0.08.pkg')).write_bytes(pkg)
o = run('check', 'me/ModBeats', '0.07 alpha'); ok(o.startswith('1 v0.08|ModBeats-Alpha-0.08.pkg|7000'), o)
ok(run('check', 'me/ModBeats', '0.08 alpha').startswith('0 '), 'same version = up to date')
ok(run('check', 'me/Missing', '0.07').startswith('-1 '), 'no internet / 404 is an error, not a crash')
ok(run('check', '../etc', '0.07').startswith('-1 ') and run('check', 'a/b/c', '0.07').startswith('-1 '), 'bad repo names are refused')
rel['assets'][1]['browser_download_url'] = 'https://evil.example.com/x.pkg'
(W / 'stub' / key('https://api.test/repos/me/ModBeats/releases?per_page=15')).write_text(json.dumps([stable, rel]))
ok(run('check', 'me/ModBeats', '0.07').startswith('0 '), 'asset from another host is ignored')
rel['assets'][1]['browser_download_url'] = 'https://github.com/me/ModBeats/releases/download/v0.08/ModBeats-Alpha-0.08.pkg'
(W / 'stub' / key('https://api.test/repos/me/ModBeats/releases?per_page=15')).write_text(json.dumps([stable, rel]))
dst = W / 'out.pkg'; ok(run('get', 'me/ModBeats', '0.07', str(dst)).startswith('0') and dst.read_bytes() == pkg and not (W / 'out.pkg.part').exists())
rel['assets'][1]['size'] = 5; (W / 'stub' / key('https://api.test/repos/me/ModBeats/releases?per_page=15')).write_text(json.dumps([stable, rel]))
dst2 = W / 'bad.pkg'; ok(run('get', 'me/ModBeats', '0.07', str(dst2)).startswith('-1') and not dst2.exists() and not (W / 'bad.pkg.part').exists(), 'wrong size is rejected')
ok(run('check', 'me/ModBeats', '0.07', 'x', 'ModBeats.pkg').startswith('1 v1.06|ModBeats.pkg'), 'the stable app picks the stable pkg')
ok(run('check', 'me/ModBeats', '0.08 alpha').startswith('0 '), 'the alpha app never offers the stable pkg')
print('update tests passed:', n)
