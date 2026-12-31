#!/usr/bin/env python3
"""Regression and comparison tests; see tests/emu.py for the environment variables.

  run.py [-v] [CASEFILE...]              compare build/Installer with the recorded results
  run.py --update [CASEFILE...]          record the results of build/Installer
  run.py --against OTHER [CASEFILE...]   compare build/Installer with another Installer binary

Every case runs in an emulator of its own, JOBS at a time (default: up to 12).  -k NAME runs only that case;
--shots DIR saves a screenshot for every "shot" step and of every case that ends waiting.

A case may start with comments that control the run:
  ; args: MINUSER AVERAGE      Shell arguments (default APPNAME TestApp; the user level is then novice)
  ; do: return click:382,243   what the user does, once the first page is up.  Steps: return, esc, help,
                               key:RAWCODE, click:X,Y, type:TEXT (_ is a space), wait:SECONDS, shot,
                               insert, eject (the floppy)
  ; disk: free=20 ro           a floppy, see Emu.floppy()
  ; fill: 1500                 a machine without fast memory, and this many KB of the 2 MB already used
  ; bare:                      run the script exactly as it is; normally (exit (quiet)) follows it
The result ends with [rc N] if the Installer returned an error.
"""
import argparse, glob, os, re
from concurrent.futures import ThreadPoolExecutor
from emu import Emu, SLOW

HERE = os.path.dirname(os.path.abspath(__file__))
BLOCKED = ' <<waits for the user'

KEYS = {'return': 0x44, 'esc': 0x45, 'help': 0x5f}

def header(script, name):
    m = re.search(r'^; ' + name + r': (.*)$', script, re.M)
    return m[1] if m else ''

def perform(e, step, shot):
    kind, _, arg = step.partition(':')
    if kind in KEYS: e.key(KEYS[kind])
    elif kind == 'key': e.key(int(arg, 0))
    elif kind == 'click': e.click(*map(int, arg.split(',')))
    elif kind == 'type': e.type(arg.replace('_', ' '))
    elif kind == 'wait': e.run(float(arg))
    elif kind == 'shot': shot()
    elif kind in ('insert', 'eject'): getattr(e, kind)()
    else: raise ValueError('unknown step ' + step)

def result(script, installer, name='', shots=None):
    steps = header(script, 'do').split()
    text = script
    if '\n; bare:' not in '\n' + script:
        text = ('' if '(welcome' in script else '(if 0 (welcome))\n') + script + '\n(exit (quiet))\n'
    e = Emu(installer, text, 'APPNAME TestApp ' + header(script, 'args'), header(script, 'disk'), header(script, 'fill'))
    n = 0
    def shot():
        nonlocal n
        if shots: e.shot(f'{shots}/{name}-{n:02d}.png'); n += 1
    try:
        if steps: e.run(4)
        for s in steps: perform(e, s, shot)
        end = e.t + 14 * SLOW
        while not e.done() and e.t < end: e.run(.5)
        out = re.sub(r'^Installer .*\n+', '', e.read('out').rstrip())       # banner of the original
        if e.read('out2'): out += '\n[out2]\n' + e.read('out2')
        rc = e.read('rc').strip()
        if rc not in ('', '0'): out += f'\n[rc {rc}]'
        if not e.done(): shot()
        return (out + ('' if e.done() else BLOCKED)).strip() + '\n'
    finally: e.close()

def cases(path):
    return re.findall(r'^@@ (\S+)\n(.*?)(?=^@@ |\Z)', open(path, encoding='latin1').read(), re.S | re.M)

def main():
    p = argparse.ArgumentParser()
    p.add_argument('--update', action='store_true')
    p.add_argument('--against')
    p.add_argument('-v', action='store_true')
    p.add_argument('-k')
    p.add_argument('--shots')
    p.add_argument('files', nargs='*')
    a = p.parse_args()
    if a.k and a.update: p.error('--update records whole files, so it cannot be used with -k')
    mine = HERE + '/../build/Installer'
    files = a.files or sorted(glob.glob(HERE + '/cases/*.txt'))
    bad = total = 0
    if a.shots: os.makedirs(a.shots, exist_ok=True)
    with ThreadPoolExecutor(int(os.environ.get('JOBS') or min(12, max(2, (os.cpu_count() or 4) - 2)))) as ex:
        # the pages of another Installer look different, so scripted clicks make no sense there
        work = [(f, [(n, ex.submit(result, s, mine, n, a.shots), a.against and ex.submit(result, s, a.against)) for n, s in cases(f)
                     if (not a.k or a.k == n) and not (a.against and header(s, 'do'))]) for f in files]
        for f, l in work:
            exp = f[:-4] + '.expected'
            if a.update:
                with open(exp, 'w', encoding='latin1') as o:
                    for n, r, _ in l: o.write(f'@@ {n}\n{r.result()}')
                print('recorded', exp)
                continue
            known = {} if a.against else dict(cases(exp))
            for n, r, other in l:
                got, want = r.result(), other.result() if other else known.get(n, '(nothing recorded)\n')
                total += 1
                if got != want: bad += 1
                if got != want or a.v: print(f'--- {os.path.basename(f)} {n}: {"DIFFERENT" if got != want else "same"}\n< {want}> {got}', end='')
    if not a.update: print(f'{total - bad} of {total} as expected')
    return bad > 0 and not a.against

if __name__ == '__main__': raise SystemExit(main())
