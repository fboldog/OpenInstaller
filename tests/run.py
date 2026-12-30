#!/usr/bin/env python3
"""Regression and comparison tests; see tests/emu.py for the environment variables.

  run.py [-v] [CASEFILE...]              compare build/Installer with the recorded results
  run.py --update [CASEFILE...]          record the results of build/Installer
  run.py --against OTHER [CASEFILE...]   compare build/Installer with another Installer binary

Every case runs in an emulator of its own, JOBS (default 8) at a time.
"""
import argparse, glob, os, re
from concurrent.futures import ThreadPoolExecutor
from emu import Emu

HERE = os.path.dirname(os.path.abspath(__file__))
BLOCKED = ' <<waits for the user'

def result(script, installer):
    e = Emu(installer, '(if 0 (welcome))\n' + script + '\n(exit (quiet))\n')
    try:
        while not e.done() and e.t < 14: e.run(.5)
        out = re.sub(r'^Installer .*\n+', '', e.read('out').rstrip())       # banner of the original
        if e.read('out2'): out += '\n[out2]\n' + e.read('out2')
        return (out + ('' if e.done() else BLOCKED)).strip() + '\n'
    finally: e.close()

def cases(path):
    return re.findall(r'^@@ (\S+)\n(.*?)(?=^@@ |\Z)', open(path, encoding='latin1').read(), re.S | re.M)

def main():
    p = argparse.ArgumentParser()
    p.add_argument('--update', action='store_true')
    p.add_argument('--against')
    p.add_argument('-v', action='store_true')
    p.add_argument('files', nargs='*')
    a = p.parse_args()
    mine = HERE + '/../build/Installer'
    files = a.files or sorted(glob.glob(HERE + '/cases/*.txt'))
    bad = total = 0
    with ThreadPoolExecutor(int(os.environ.get('JOBS', 8))) as ex:
        work = [(f, [(n, ex.submit(result, s, mine), a.against and ex.submit(result, s, a.against)) for n, s in cases(f)]) for f in files]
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
