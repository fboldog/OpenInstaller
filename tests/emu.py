"""Drives a headless Copperline emulator (https://github.com/CopperlineHQ/Copperline) through its JSON-RPC control port.

Environment:
  COPPERLINE  the copperline executable       (default: found in PATH)
  KICKSTART   an A1200 Kickstart 3.1 ROM image
  MACHINE     its profile, e.g. A500 for a 68000   (default: A1200; the ROM must fit)
  SLOW        factor for all waiting times, e.g. 4 for an A500
  WORKBENCH   a directory holding the unpacked Workbench 3.1 disk (e.g. xdftool workbench31.adf unpack DIR)
"""
import json, os, re, shutil, socket, subprocess, sys, tempfile, time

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

SLOW = float(os.environ.get('SLOW') or 1)

def setting(name, default=None):
    v = os.environ.get(name) or default
    if not v or not os.path.exists(v): sys.exit(f'{name} is not set or does not exist (see tests/emu.py)')
    return os.path.abspath(v)

class Emu:
    """A temporary machine: self.host is the drawer mounted as HOST:, self.sys the boot volume."""
    def __init__(self, installer, script, args='APPNAME TestApp', disk='', fill=''):
        """disk: options of a floppy, see floppy(); fill: KB of memory to use up before the Installer starts."""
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
            if fill:
                with open(self.host + '/fill', 'wb') as g: g.write(bytes(int(fill) * 1024))
                f.write('C:Copy HOST:fill RAM:\n')
            f.write(f'InstallerT SCRIPT HOST:probe {args} >HOST:out\necho >HOST:rc $RC\necho done >HOST:done\n')
        with open(d + '/c.toml', 'w') as f: f.write(f'''rom = "{setting('KICKSTART')}"
[machine]
profile = "{os.environ.get('MACHINE', 'A1200')}"
[memory]
fast = "{'0' if fill else '8M'}"
[audio]
output_enabled = false
{self.floppy(disk) if disk else ''}[[filesys]]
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

    def floppy(self, options):
        """A disk named TestDisk with "victim" (40000 bytes), "small" and "drawer/file" on it.
        Options: free=KB leaves only that much space, ro protects it, out leaves it out of the drive until insert()."""
        adf, d = self.dir + '/d.adf', self.dir + '/disk'
        o = dict(x.partition('=')[::2] for x in options.split())
        os.makedirs(d + '/drawer')
        for n, size in ('victim', 40000), ('small', 10), ('drawer/file', 10):
            with open(f'{d}/{n}', 'w') as f: f.write(('old ' * size)[:size])
        def xdf(*a): return subprocess.run(['xdftool', adf, *a], check=True, capture_output=True, text=True).stdout
        xdf('create', '+', 'format', 'TestDisk', 'ffs', '+', 'write', d + '/victim', '+', 'write', d + '/small',
            '+', 'makedir', 'drawer', '+', 'write', d + '/drawer/file', 'drawer/file')
        if 'free' in o:
            blocks = int(re.search(r'free: +(\d+)', xdf('info'))[1]) - 2 * int(o['free'])
            with open(d + '/fill', 'wb') as f: f.write(bytes(512 * (blocks * 72 // 73 - 1)))
            xdf('write', d + '/fill')
        return f'[floppy]\nspeed = 0\n' + (
            '' if 'out' in o else f'[floppy.df0]\npath = "{adf}"\nwrite_protected = {str("ro" in o).lower()}\n')

    def call(self, method, **params):
        self.n += 1
        self.f.write(json.dumps(dict(jsonrpc='2.0', id=self.n, method=method, params=params)) + '\n')
        self.f.flush()
        while True:
            r = json.loads(self.f.readline())
            if r.get('id') == self.n:
                if 'error' in r: raise RuntimeError(r['error'])
                return r['result']

    def run(self, secs): self.t += secs * SLOW; self.call('run_until', seconds=self.t)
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
    def insert(self): self.call('media.floppy.insert', drive=0, path=self.dir + '/d.adf'); self.run(4)
    def eject(self): self.call('media.floppy.eject', drive=0); self.run(1)
    def done(self): return os.path.exists(self.host + '/done')
    def read(self, name):
        try: return open(f'{self.host}/{name}', encoding='latin1').read()
        except FileNotFoundError: return ''
    def close(self):
        if self.p: self.p.terminate(); self.p.wait()
        self.log.close()
        shutil.rmtree(self.dir, ignore_errors=True)
