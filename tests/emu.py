"""Drives a headless Copperline emulator (https://github.com/CopperlineHQ/Copperline) through its JSON-RPC control port.

Environment:
  COPPERLINE  the copperline executable       (default: found in PATH)
  KICKSTART   an A1200 Kickstart 3.1 ROM image
  WORKBENCH   a directory holding the unpacked Workbench 3.1 disk (e.g. xdftool workbench31.adf unpack DIR)
"""
import json, os, shutil, socket, subprocess, sys, tempfile, time

STARTUP = """C:SetPatch QUIET
FailAt 21
C:MakeDir RAM:T RAM:Clipboards RAM:ENV RAM:ENV/Sys RAM:Help
Assign >NIL: ENV: RAM:ENV
Assign >NIL: T: RAM:T
Assign >NIL: REXX: S:
Assign >NIL: HELP: RAM:Help
Assign >NIL: LOCALE: SYS:Locale
C:IPrefs
Stack 20000
Execute HOST:go
EndCLI >NIL:
"""

def setting(name, default=None):
    v = os.environ.get(name) or default
    if not v or not os.path.exists(v): sys.exit(f'{name} is not set or does not exist (see tests/emu.py)')
    return os.path.abspath(v)

class Emu:
    """A temporary machine: self.host is the drawer mounted as HOST:, self.sys the boot volume."""
    def __init__(self, installer, script, args='APPNAME TestApp'):
        here = os.path.dirname(os.path.abspath(__file__))
        self.dir = d = tempfile.mkdtemp(prefix='openinstaller-')
        self.host, self.sys, self.t, self.n, self.p = d + '/host', d + '/sys', 0, 0, None
        shutil.copytree(here + '/fixtures', self.host)
        shutil.copytree(setting('WORKBENCH'), self.sys)
        os.makedirs(self.sys + '/Locale/Catalogs', exist_ok=True)
        shutil.copy(installer, self.sys + '/C/InstallerT')
        with open(self.sys + '/S/Startup-Sequence', 'w') as f: f.write(STARTUP)
        with open(self.host + '/probe', 'w', encoding='latin1') as f: f.write(script)
        with open(self.host + '/go', 'w') as f:
            f.write(f'InstallerT SCRIPT HOST:probe {args} >HOST:out\necho done >HOST:done\n')
        with open(d + '/c.toml', 'w') as f: f.write(f'''rom = "{setting('KICKSTART')}"
[machine]
profile = "A1200"
[memory]
fast = "8M"
[audio]
output_enabled = false
[[filesys]]
path = "{self.sys}"
volume = "Workbench"
bootpri = 6
[[filesys]]
path = "{self.host}"
volume = "HOST"
''')
        self.log = open(d + '/log', 'w')
        self.p = subprocess.Popen([setting('COPPERLINE', shutil.which('copperline')), '--factory', '-c', d + '/c.toml', '--noaudio',
                                   '--control', ':0', '--control-info', d + '/i.json'], stdout=self.log, stderr=self.log, cwd=d)
        for _ in range(100):
            time.sleep(.1)
            if os.path.exists(d + '/i.json') and os.path.getsize(d + '/i.json'): break
        else: raise RuntimeError('emulator did not start: ' + open(d + '/log').read()[-1000:])
        info = json.load(open(d + '/i.json'))
        host, port = info['listen'].rsplit(':', 1)
        self.f = socket.create_connection((host, int(port))).makefile('rw')
        self.call('hello', token=info['token'])

    def call(self, method, **params):
        self.n += 1
        self.f.write(json.dumps(dict(jsonrpc='2.0', id=self.n, method=method, params=params)) + '\n')
        self.f.flush()
        while True:
            r = json.loads(self.f.readline())
            if r.get('id') == self.n:
                if 'error' in r: raise RuntimeError(r['error'])
                return r['result']

    def run(self, secs): self.t += secs; self.call('run_until', seconds=self.t)
    def shot(self, path): self.call('capture.screenshot', path=os.path.abspath(path))
    def key(self, raw): self.call('input.key', rawkey=raw); self.run(.9)
    def type(self, text): self.call('input.type', text=text); self.run(.12 * len(text) + .3)
    def click(self, x, y):
        for tolerance in (1, 2, 5):             # list rows are only 9 lines high
            try: self.call('input.mouse_to', x=x, y=y, tolerance=tolerance); break
            except RuntimeError:
                if tolerance == 5: raise
        self.t = max(self.t, self.call('run_until', seconds=self.t + .02).get('seconds', 0))
        self.run(.1)
        self.call('input.mouse', dx=0, dy=0, left=True); self.run(.12)
        self.call('input.mouse', dx=0, dy=0, left=False); self.run(.5)
    def done(self): return os.path.exists(self.host + '/done')
    def read(self, name):
        try: return open(f'{self.host}/{name}', encoding='latin1').read()
        except FileNotFoundError: return ''
    def close(self):
        if self.p: self.p.terminate(); self.p.wait()
        self.log.close()
        shutil.rmtree(self.dir, ignore_errors=True)
