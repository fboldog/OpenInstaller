# OpenInstaller

A free implementation of the AmigaOS *Installer*, the program that runs installation scripts. The user interface
uses only Intuition and GadTools; no MUI, ReAction or other toolkit is needed. One plain 68000 executable of about
75 KB runs on AmigaOS 3.1 and up.

(If you prefer a MUI interface, look at [InstallerLG](https://github.com/sodero/InstallerLG).)

## Use

Copy `build/Installer` to `C:` and start installation icons as usual, or from a Shell:

    Installer SCRIPT,APPNAME,MINUSER,DEFUSER,LOGFILE,LANGUAGE,NOPRETEND/S,NOLOG/S,NOPRINT/S

The same settings are read from tooltypes when started from Workbench: `SCRIPT`, `APPNAME`, `MINUSER`, `DEFUSER`,
`LOGFILE`, `LANGUAGE`, and `PRETEND`, `LOG`, `NOPRINT` which switch the feature off when set to `FALSE`.
Its version is 47.100, so version checks written for the original pass.

Return/Enter means *Proceed*, Esc means *Abort*, Help opens the help page. Text and lists that do not fit scroll. If the screen font
is too large for the screen, topaz 8 is used.

`examples/Install-OpenInstaller` is a small script that installs the program with itself. Keep your original
Installer until you have tried this one with the scripts you care about.

## Language

The statements of Installer 43.3 are implemented, plus those V44 and later added that make sense here (`trace`/`retrace`, `(back)`,
`querydisplay`, `openwbobject`, `showwbobject`, `closewbobject`, ...).
Behaviour was matched to the original by running the same small scripts through both.

Known differences:

- `showmedia`, `setmedia`, `closemedia` and `effect` are accepted and do nothing.
- `(compression)` in `copyfiles` stops with an error.
- The return code tells how it went: 0, 10 after an abort, 20 after an error. The original always returns 0, so a Shell script
  that calls Installer may need `FailAt 21` to carry on after a failed installation.
- A file that is being replaced survives a failed or aborted copy, unless the disk has no room for both versions. The new one is
  first written as `OInstall.tmp` in the same drawer.
- `trap` returns 0 when nothing went wrong; the original returns a leftover value.
- `copylib` also installs files without a version string if the destination does not exist yet.
- `openwbobject` and friends need workbench.library 44; otherwise they return 0.
- Several slips that stop the original are tolerated, for example stray parameters inside `(debug ...)`, line breaks in strings
  or an odd range given to `substr`.
- Error messages are worded differently.

## Build

    make docker     # m68k-amigaos-gcc from a container, IMAGE=... to use another one
    make            # m68k-amigaos-gcc (with libnix) from your PATH

`catalogs/OpenInstaller.cd` is generated from `src/strings.h` and is the base for translations
(`OpenInstaller.catalog`). None are included yet.

| File | Contents |
|---|---|
| `src/parse.c`, `src/eval.c` | parser, evaluator, control statements |
| `src/funcs.c` | arithmetic, strings, queries |
| `src/files.c`, `src/sys.c` | file statements; icons, user-startup, running programs, assigns |
| `src/ask.c`, `src/gui.c` | `ask...` statements; the window and its pages |
| `src/log.c`, `src/mem.c`, `src/main.c` | log file; temporary memory and errors; startup, arguments, welcome pages |

## Tests

`make test` runs 280 small scripts, each in its own headless [Copperline](https://github.com/CopperlineHQ/Copperline) emulator, and
compares the output with recorded results (under a minute on a fast PC). You supply the emulator, a Kickstart 3.1 ROM and
Workbench 3.1 files; see `tests/emu.py`. Some cases also press keys and click through the pages; `--shots DIR` saves screenshots.
Others use full, write-protected or missing disks, little memory and broken scripts; `tests/run.py` explains their header lines.
`tests/run.py --against FILE` compares with another Installer binary instead.

The recorded results are those of OpenInstaller itself: they catch changes, they are not a claim that the original does the same.

## Origin

Written from the public documentation (Installer.doc, Installer.guide, the V44 and NDK 3.2 notes) and by observing how the original
program behaves. The original was not disassembled, and no code from it or from InstallerLG was used.

MIT license, see `LICENSE`. "Installer" and AmigaOS belong to their respective owners.
