#!/usr/bin/env python3
"""The lobby (v2.0.0) on one machine: several boot menus over loopback with
scripted keys, each starting a real DOOM from what its menu wrote, as
rdoom-launch does. No Raspberry Pi needed; the shareware WAD.

  scripts/lobby-test.py               every case, side by side
  scripts/lobby-test.py match2 ...    those
  LOBBY_SHOTS=<folder>                keep pictures of the menus there
"""
import os, re, shutil, signal, subprocess, sys, tempfile, threading, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LOADER = os.environ.get('LOADER', ROOT + '/src/tests/loader-ppm')
DOOM = os.environ.get('DOOM', ROOT + '/DOOM/linuxdoom-1.10/build-ppm/rdoom')
IWAD = ROOT + '/WADs/doom1.wad'
SHOTS = os.environ.get('LOBBY_SHOTS')

def w(n): return ['wait'] * n           # 0.2 s each
OPEN = ['down', 'enter', 'enter', 'enter']      # Multiplayer, Host, the WAD
HOST = OPEN + ['up', 'enter']                   # ...its settings, Open
JOIN = ['down', 'enter', 'down', 'enter', *w(14), 'enter', *w(8)]

class Pi:
    def __init__(s, tmp, i, port, wad=IWAD, name='doom1.wad', version='v2.0.0', smooth='1'):
        s.d = f'{tmp}/{i}'; s.i = i; s.visits = 0; s.choices = []; s.logs = []; s.doom = []
        os.makedirs(s.d + '/WADs'); os.makedirs(s.d + '/saves')
        data = open(wad, 'rb').read() if isinstance(wad, str) else wad
        open(f'{s.d}/WADs/{name}', 'wb').write(data)
        open(s.d + '/version', 'w').write(version + ' 2026\n')
        s.last = ''
        s.env = dict(os.environ, HOME=s.d, DOOMWADDIR=s.d + '/WADs', RDOOM_LOADER_CHOICE=s.d + '/choice',
            RDOOM_LOADER_LANSTATE=s.d + '/state', RDOOM_LANRESULT=s.d + '/result', RDOOM_LAN_PORT=str(port),
            RDOOM_LAN_BCAST='127.255.255.255', RDOOM_LAN_NAME=f'Pi {4 + i % 2}', RDOOM_VERSION_FILE=s.d + '/version',
            RDOOM_LOADER_SETTINGS=s.d + '/settings.env', RDOOM_AUDIO='0', RDOOM_FAKE_VSYNC_HZ='60',
            RDOOM_UNCAPPED=smooth, RDOOM_FAKE_WAV=s.d + '/x.wav')

    def menu(s, keys):
        """One visit to the menu; what it chose, or None"""
        s.visits += 1
        if os.path.exists(s.d + '/choice'): os.unlink(s.d + '/choice')
        env = dict(s.env, RDOOM_LOADER_SCRIPT=','.join(keys), RDOOM_LOADER_LAST=s.last, RDOOM_FAKE_PANEL='640x400',
                   RDOOM_FAKE_FRAME='999999')
        if SHOTS:
            env.update(RDOOM_FAKE_FRAME='30', RDOOM_FAKE_EVERY='30', RDOOM_FAKE_COUNT='999',
                       RDOOM_FAKE_OUT=f'{SHOTS}/{os.path.basename(os.path.dirname(s.d))}-pi{s.i}-visit{s.visits}-%04d.ppm')
        s.p = subprocess.Popen([LOADER], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = s.p.communicate()[0].decode(errors='replace'); s.logs.append(out)
        if s.p.returncode < 0 and s.p.returncode != -signal.SIGINT: raise RuntimeError(f'the menu crashed: {out[-300:]}')
        if not os.path.exists(s.d + '/choice'): return None
        lines = open(s.d + '/choice').read().split('\n')
        c = dict(wad=lines[0], kind=lines[1], base=lines[2], args=[], env={})
        for l in lines[3:]:
            k, _, v = l.partition(' ')
            if k == 'arg': c['args'].append(v)
            if k == 'env': c['env'].update([v.split('=')])
            if k == 'key': s.last = v
        s.choices.append(c)
        return c

    def play(s, c, secs):
        """DOOM as chosen; quits after secs (None: when it ends itself)"""
        env = dict(s.env, RDOOM_FAKE_PANEL='320x200', RDOOM_FAKE_FRAME='999999', RDOOM_STATEHASH='2',
                   RDOOM_RANDINPUT=str(s.i + 3), **c['env'])
        log = open(f'{s.d}/doom{len(s.doom)}.log', 'w+')
        s.p = subprocess.Popen([DOOM, '-iwad', c['wad'], *c['args']], env=env, stdout=log, stderr=subprocess.STDOUT)
        try: s.p.wait(secs if secs else 40)
        except subprocess.TimeoutExpired:
            s.p.send_signal(signal.SIGINT); s.p.wait(8)
        log.seek(0); t = log.read()
        s.doom.append(re.findall(r'STATEHASH (map \S+ tic \d+ .*)', t)); s.last_doom = t
        return s.p.returncode

def together(*fns):
    err = []
    def go(f):
        try: f()
        except Exception as e: err.append(repr(e))
    ts = [threading.Thread(target=go, args=(f,)) for f in fns]
    for t in ts: t.start()
    for t in ts: t.join()
    if err: raise RuntimeError('; '.join(err))

def same(pis, g):
    h = [p.doom[g] for p in pis]; n = min(map(len, h))
    bad = next((k for k in range(n) if len({x[k] for x in h}) > 1), None)
    if bad is not None: raise RuntimeError(f'game {g + 1}: the worlds differ: {[x[bad] for x in h]}')
    if n < 60: raise RuntimeError(f'game {g + 1}: only {n} tics; {[p.last_doom[-200:] for p in pis]}')
    return n

def match(tmp, port, n, setup=(), smooth=('1',) * 4):
    """n menus agree on a game and play it; the host quits, all are back in
    the lobby, and play again"""
    pis = [Pi(tmp, i, port, smooth=smooth[i]) for i in range(n)]
    def host():
        h = pis[0]
        c = h.menu(OPEN + list(setup) + (['up', 'enter'] if not setup else []) + w(34) + ['enter'])
        h.play(c, 6)
        c = h.menu(w(22) + ['enter'])
        h.play(c, 6)
    def guest(p):
        def f():
            c = p.menu(JOIN + ['enter'])
            p.play(c, None)
            c = p.menu(w(5) + ['enter'] + w(9) + ['enter'])      # (the notice away; ready)
            p.play(c, None)
        return f
    together(host, *[guest(p) for p in pis[1:]])
    a, b = same(pis, 0), same(pis, 1)
    ms = {[c['args'][1] for c in p.choices][0] for p in pis} | {p.choices[1]['args'][1] for p in pis}
    if len(ms) != 2: raise RuntimeError(f'match numbers {ms}')
    return pis, f'{a} and {b} tics compared'

def case_match2(tmp, port): return match(tmp, port, 2)[1]
def case_match4(tmp, port):
    # deathmatch, frag limit up, Classic for all (one is on Smooth), Open
    keys = ['right', *['down'] * 6, 'right', 'down', 'down', 'right', 'down', 'enter']
    pis, m = match(tmp, port, 4, keys, ('1', '0', '1', '0'))
    a = [' '.join(p.choices[0]['args'][4:]) for p in pis]
    e = [p.choices[0]['env'] for p in pis]
    if '-deathmatch' not in a[0] or any('-frags 25' not in x for x in a) or any(x != {'RDOOM_UNCAPPED': '0'} for x in e):
        raise RuntimeError(f'options: {a} {e}')
    return m + '; ' + a[0]

def refusal(tmp, port, want, **k):
    """A guest that can't play this game: told why, and the host can't start"""
    h, g = Pi(tmp, 0, port), Pi(tmp, 1, port, **k)
    out = []
    def host(): out.append(h.menu(HOST + w(30) + ['enter'] + w(3)))
    def guest():
        t = threading.Thread(target=lambda: out.append(g.menu(JOIN + ['enter'] + w(6)))); t.start(); t.join()
    t = threading.Thread(target=lambda: (time.sleep(10.5), h.p.send_signal(signal.SIGINT), g.p.send_signal(signal.SIGINT)))
    t.start(); together(host, guest); t.join()
    if out != [None, None]: raise RuntimeError(f'it started anyway: {out}')
    if want not in g.logs[0]: raise RuntimeError(f'the guest was told: {g.logs[0][-300:]}')
    return want

def case_missing(tmp, port):
    return refusal(tmp, port, "YOU DON'T HAVE DOOM1.WAD", wad=open(IWAD, 'rb').read() + b'x' * 16, name='mine.wad')
def case_other(tmp, port):
    return refusal(tmp, port, "YOUR DOOM1.WAD ISN'T THE SAME", wad=open(IWAD, 'rb').read() + b'x' * 16)
def case_version(tmp, port):
    return refusal(tmp, port, 'THE HOST RUNS ANOTHER VERSION', version='v2.1.0')

CASES = {k[5:]: v for k, v in list(globals().items()) if k.startswith('case_')}
names = sys.argv[1:] or list(CASES)
ok = {}
def run(name, port):
    tmp = tempfile.mkdtemp(); d = f'{tmp}/{name}'; os.mkdir(d)
    try: ok[name] = (True, CASES[name](d, port))
    except Exception as e: ok[name] = (False, str(e))
    if ok[name][0]: shutil.rmtree(tmp)
    print(f"  {'PASS' if ok[name][0] else 'FAIL'}  lobby {name}: {ok[name][1]}" + ('' if ok[name][0] else f'  ({tmp})') + '\n', end='', flush=True)   # (one write: the cases run side by side)
base = 20000 + os.getpid() % 4000 * 8
ts = [threading.Thread(target=run, args=(n, base + 4 * k)) for k, n in enumerate(names)]
for t in ts: t.start()
for t in ts: t.join()
sys.exit(0 if all(v[0] for v in ok.values()) else 1)
