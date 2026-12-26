#!/usr/bin/env python3
"""Network games on one machine (v2.0.0): several DOOMs over loopback, each
with its own busy player (RDOOM_RANDINPUT), the whole world compared on
every tic (RDOOM_STATEHASH=2). No Raspberry Pi needed; the shareware WAD.

  scripts/lan-test.py            every case, side by side (about a minute)
  scripts/lan-test.py coop2 ...  those
"""
import os, re, shutil, signal, subprocess, sys, tempfile, threading, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOOM = os.environ.get('DOOM', ROOT + '/DOOM/linuxdoom-1.10/build-ppm/rdoom')
IWAD = os.environ.get('LAN_IWAD', ROOT + '/WADs/doom1.wad')
MAP = os.environ.get('LAN_MAP', '1 1').split()
SECS = float(os.environ.get('LAN_SECS', 14))

# name: players, host's options, RDOOM_LANFAULT, per-player environment, what happens
CASES = {
    'coop2':    dict(n=2, args=['-skill', '4']),
    'dm4':      dict(n=4, args=['-skill', '4', '-deathmatch']),
    'classic':  dict(n=2, args=['-skill', '3', '-altdeath'], env=[{'RDOOM_UNCAPPED': '0'}] * 2),
    'mixed':    dict(n=2, args=['-skill', '4'], env=[{'RDOOM_UNCAPPED': '0'}, {'RDOOM_HIRES': '1'}]),
    'loss':     dict(n=3, args=['-skill', '4'], fault='10,3,6'),
    'leave':    dict(n=3, args=['-skill', '4', '-deathmatch'], event=('INT', 2)),
    'cable':    dict(n=3, args=['-skill', '4'], event=('KILL', 1)),
    'hostgone': dict(n=2, args=['-skill', '4'], event=('INT', 0)),
    'late':     dict(n=2, args=['-skill', '2'], start=[2.0, 0]),
    'broken':   dict(n=3, args=['-skill', '4'], env=[{}, {}, {'RDOOM_LANBREAK': '150'}]),
    # everyone, with letters that are also keys; given up half way; to one player only
    'chat':     dict(n=3, args=['-skill', '1'], norand=True, env=[
                    {'RDOOM_TYPE': '60,twe quaz, -=work!\r'}, {'RDOOM_TYPE': '60,tnot this\x1b' + 'thi zoe; ok\r'},
                    {'RDOOM_TYPE': '60,gnobody\x1bighost\r'}]),
    # a co-op level done: its results, then the next one
    'nextmap':  dict(n=2, args=['-skill', '4'], env=[{'RDOOM_LANEXIT': '100'}] * 2),
    # player 3 never comes; 2 tires of waiting (Escape)
    'giveup':   dict(n=2, args=['-skill', '4'], players=3, env=[{}, {'RDOOM_TYPE': '0,\x1b'}]),
    'differ':   dict(n=2, args=['-skill', '4'], extra=[[], ['-boom']]),
}

def run(name, port, out):
    c, n = CASES[name], CASES[name]['n']
    tmp = tempfile.mkdtemp(prefix='lan-' + name)
    procs, logs = [], []
    for i in range(n):
        home = f'{tmp}/{i}'; os.mkdir(home)
        env = dict(os.environ, HOME=home, DOOMWADDIR=os.path.dirname(IWAD), RDOOM_AUDIO='0',
                   RDOOM_FAKE_PANEL='320x200', RDOOM_FAKE_VSYNC_HZ='60', RDOOM_FAKE_FRAME='999999',
                   RDOOM_RANDINPUT=str(i + 7), RDOOM_STATEHASH='2', RDOOM_LANRESULT=home + '/result')
        if 'fault' in c: env['RDOOM_LANFAULT'] = c['fault']
        if 'norand' in c: del env['RDOOM_RANDINPUT']
        env.update(c.get('env', [{}] * n)[i])
        a = [DOOM, '-iwad', IWAD, '-lanport', str(port), '-lansession', str(port)]
        a += ['-lanhost', str(c.get('players', n)), '-warp', *MAP, *c['args']] if i == 0 else ['-lanjoin', '127.0.0.1', str(i + 1)]
        # every machine gets the same options from the lobby but for the host's settings
        a += c.get('extra', [[]] * n)[i]
        logs.append(open(home + '/log', 'w+'))
        time.sleep(c.get('start', [0] * n)[i - 1] if i and 'start' in c else 0)
        procs.append(subprocess.Popen(a, env=env, stdout=logs[i], stderr=subprocess.STDOUT))
    gone = None
    if name in ('differ', 'giveup'):
        time.sleep(4)
    else:
        if 'event' in c:
            time.sleep(SECS / 2)
            sig, gone = c['event']
            procs[gone].send_signal(getattr(signal, 'SIG' + sig))
            time.sleep(SECS / 2 + (4 if sig == 'KILL' else 0))
        else:
            time.sleep(SECS)
    alive = [p.poll() is None for p in procs]
    for p in reversed(procs):
        if p.poll() is None: p.send_signal(signal.SIGINT)
    for p in procs:
        try: p.wait(5)
        except subprocess.TimeoutExpired: p.kill(); p.wait()
    text = []
    for l in logs: l.seek(0); text.append(l.read()); l.close()
    res = [open(f'{tmp}/{i}/result').read().strip() if os.path.exists(f'{tmp}/{i}/result') else '' for i in range(n)]
    hashes = [re.findall(r'STATEHASH (map \S+ tic \d+) things (\d+) hash (\w+)', t) for t in text]
    notes, ok = [], True
    if name == 'differ':
        ok = "isn't the same" in text[1] and not hashes[1]
        ok = ok and "ISN'T THE SAME" in res[1]
        notes.append('refused' if ok else 'NOT refused: ' + text[1][-200:])
    elif name == 'giveup':
        ok = not any(alive) and not any(hashes) and res == ['SOMEONE LEFT BEFORE THE START', '']
        notes.append(f'both back at the menu: {res}' if ok else f'alive {alive}, {res}')
    else:
        if name == 'broken':    # one world goes wrong at tic 150: noticed, by all
            ok = all('OUT OF STEP' in r for r in res) and all(150 < len(h) < 190 for h in hashes)
            out[name] = (ok, f'stopped at tics {[len(h) for h in hashes]}: {res}', tmp); return
        # the same worlds, tic by tic, as far as each got
        short = min(len(h) for h in hashes) if hashes else 0
        for i in range(1, n):
            k = min(len(hashes[0]), len(hashes[i]))
            bad = next((j for j in range(k) if hashes[0][j] != hashes[i][j]), None)
            if bad is not None:
                ok = False; notes.append(f'player {i+1} differs at {hashes[0][bad]} / {hashes[i][bad]}')
        want = int(SECS * 35 * (0.35 if gone is not None else 0.7))
        if short < want and name != 'nextmap': ok = False; notes.append(f'only {short} tics (want {want})')
        if gone is None and not all(alive): ok = False; notes.append(f'stopped early: {alive}')
        if name == 'nextmap':
            if not all(h and h[-1][0].startswith('map 1.2') for h in hashes): ok = False
            notes.append(f'ended on {[h[-1][0] if h else None for h in hashes]}')
        if name == 'chat':
            heard = [re.findall(r'^CHAT (.*)', t, re.M) for t in text]
            want_c = [['Indigo: HI ZOE; OK'], ['Brown: GHOST', 'Green: WE QUAZ, -=WORK!'], ['Green: WE QUAZ, -=WORK!', 'Indigo: HI ZOE; OK']]
            if [sorted(h) for h in heard] != want_c: ok = False
            notes.append(f'heard {heard}')
        if name in ('leave', 'cable'):
            stay = [i for i in range(n) if i != gone]
            more = min(len(hashes[i]) for i in stay) - len(hashes[gone])
            if not all(alive[i] for i in stay) or more < 35: ok = False; notes.append(f'the others stopped too ({more} tics more)')
            else: notes.append(f'{more} tics on without player {gone+1}')
        if name == 'hostgone':
            if alive[1] or 'HOST' not in res[1]: ok = False
            notes.append('player 2: ' + (res[1] or '(no message)'))
        notes.insert(0, f'{short} tics compared')
    lan = [m.group(1) for t in text for m in re.finditer(r'LAN: \d+ tics, (.*)', t)]
    if lan: notes.append(' | '.join(lan))
    errs = [e for t in text for e in re.findall(r'^Error: .*', t, re.M)]
    if errs: ok = False; notes += errs[:2]
    out[name] = (ok, '; '.join(notes), tmp)

names = sys.argv[1:] or list(CASES)
out, threads = {}, []
base = 20000 + os.getpid() % 20000
for k, nm in enumerate(names):
    t = threading.Thread(target=run, args=(nm, base + k, out)); t.start(); threads.append(t)
for t in threads: t.join()
bad = 0
for nm in names:
    ok, note, tmp = out.get(nm, (False, 'crashed', ''))
    print(f"  {'PASS' if ok else 'FAIL'}  lan {nm}: {note}" + ('' if ok else f'  [{tmp}]'))
    if ok: shutil.rmtree(tmp, ignore_errors=True)
    bad += not ok
sys.exit(bad > 0)
