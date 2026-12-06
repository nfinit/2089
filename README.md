2089: An industry-standard implementation of 2048
---------------------------------------------------------------------------

![2089 on the CDE desktop of AIX 4.3.3: the curses and line-mode frontends in dtterm, the Motif frontend, and 2048 in Application Manager](doc/cde-desktop.png)

Gabriele Cirulli's [2048](https://github.com/gabrielecirulli/2048) is a famously addictive, simple game with many adaptations and ports across different platforms. **2089** is yet another one of these projects, but unlike most others, the goal from the start is to run on _anything_. 2089's modular architecture supports all kinds of potential "frontends" to a shared core engine, from line-mode terminal adaptations running on hardcopy teletypes to server-side CGI interfaces, all written in standard C89 for maximum portability.

2089 is the project and its engine; the programs it builds are named after the game itself: `2048` on a terminal, `x2048` and `xm2048` under X, and `2048.exe` on Windows CE. Where another 2048 is installed already, `make install NAME=2089` installs them as `2089`, `x2089` and `xm2089` instead.

## Bundled frontends
- VT52+ `curses` TUI with up to 256-color support
- Universal line-mode TUI for dumb/unsupported terminals and teletypes
- Basic mono/color X11 GUI
- Mono/color X11/Motif 2.x GUI with optional CDE integration
- Windows CE (H/PC) GUI, full screen or in a floating window

Testing for TUI clients performed on both Linux and AIX 4.3 with Ericom PowerTerm 525 clients, X11 clients thus far tested on AIX 4.3 only.

## Binary distribution for AIX

Each [release](https://github.com/nfinit/2089/releases) comes with a ready-built
tarball for AIX 4.3.3 on PowerPC, with all three programs, their manual pages and the
CDE files. It needs nothing beyond the base system (curses, X11 and Motif):

```sh
zcat 2089-1.0.0-aix4.3.3-ppc.tar.Z | tar -xf -
cd 2089-1.0.0-aix4.3.3-ppc
./install.sh -c             # to /usr/local, and onto the CDE desktop
```

Run as root, `install.sh` installs for every user; otherwise, give it a place of your
own with `-p $HOME`, and `-c` puts 2048 on your own desktop (in `~/.dt`). `-n` shows
what it would do without doing it. On other systems, build from source.

## Build requirements

- A C89 compiler
- Optional but recommended: POSIX (or GNU) `make`

## Building

On Unix-like systems:

```sh
make                # the text frontend and the tests, plus the full program
                    # (frontend/curses/2048) if a curses library can be found
make text           # the text frontend and the tests only
make run            # build, then play (make run ARGS="-u -s 5" passes options)
make check          # run the tests
```

`make install` copies the program to `/usr/local/bin` as `2048` (the full program if
it was built, else the text frontend), with `x2048` and `xm2048` too if `make x11`
built them, and their manual pages, `2048(6)`, `x2048(6)` and `xm2048(6)`, to
`/usr/local/man/man6`. Name another place with `PREFIX`, such as your own `bin`, and
other names with `NAME`, if another 2048 is in the way:

```sh
make x11 install PREFIX=$HOME       # ~/bin/2048 ... and ~/man/man6/2048.6 ...
make x11 install NAME=2089          # 2089, x2089 and xm2089, and 2089(6) ...
```

The programs go by the names they're run as, in their messages and in the command
that carries on a game. Their files keep the project's name whatever the programs are
called: `~/.2089`, `~/.xm2089` and saved games (`*.2089`).

The pages are plain `-man` source, which `man` formats itself. AIX's `man` looks only
in `/usr/share/man` and `/usr/dt/man` unless told otherwise: put
`MANPATH=/usr/local/man:/usr/share/man:/usr/dt/man` in `/etc/environment` or your
profile, or try one with `man -M /usr/local/man 2048`.

`make` uses `cc` by default; name another compiler with `CC`:

```sh
make CC=c89
```

Without `make`, compile the core (`2089.c`, `rng89.c`) with the program
(`frontend/main.c`, `frontend/common.c`) and line mode (`frontend/text/text.c`), telling
the compiler where the headers are; for the full program, add `-DT89_CURSES`,
`frontend/curses/curses.c` and the curses library:

```sh
cc -I. -Ifrontend -o 2048 frontend/main.c frontend/text/text.c frontend/common.c 2089.c rng89.c
cc -I. -Ifrontend -DT89_CURSES -o 2048 frontend/main.c frontend/text/text.c \
    frontend/curses/curses.c frontend/common.c 2089.c rng89.c -lcurses
```

The core needs no C library at all, so it builds for freestanding targets too. The text
frontend needs only the standard C89 library: it works on any terminal, from a teletype
up (`2048 -h` for options; `-k` gives a compact display for slow lines). The full
program plays full screen through curses, and falls back to line mode by itself when
the terminal can't (a pipe, an unknown or hardcopy terminal, a screen too small for the
board) or when asked with `-t`. It needs an X/Open curses (SVR4 curses, ncurses, NetBSD curses,
PDCurses); if the library isn't found (`make` tries `-lcurses`, `-lncurses`, and those with `-ltinfo` or
`-ltermcap`), name it: `make CURSES='-L/opt/lib -lcurses'`.

Full screen, the best score for each board size is kept in `~/.2089`, as the save
string of the game that made it (so `2048 -l` brings it back). To keep it somewhere
else, build with `-DT89_SCORES='"/path/to/file"'`.

### X11

Two programs play in a window of their own under the X Window System, sharing the
board code in `frontend/x11`:

- `x2048` (`frontend/x11/xlib`) needs only Xlib (`-lX11`), so it builds wherever X11 does.
- `xm2048` (`frontend/x11/motif`) is a Motif-native application (Motif 2.0 or later)
  that runs on its own under any window manager and integrates with CDE where there
  is one (below). It's as compact as CDE's own tools: menus, the scores in sunken
  fields, tiles raised with Motif bevels, optional arrow buttons to play with the mouse
  (View > Arrow Buttons, or `-arrows`), a status line, and dialogs to start a new game
  (of another size, or by its number), open and save games as files, copy or paste save
  strings and see (or clear) the best score for each size. Under CDE its tiles can take
  the colors of the desktop palette, following Style Manager (`-colors desktop`); past
  2048, Options > Extended Colors (on unless `+extended`) can be turned off for the
  original's one dark color.

```sh
make x11                    # x2048, and xm2048 if Motif can be found
make xlib                   # or one at a time
make motif
make x11 X11INC=-I/usr/X11R6/include X11LIB="-L/usr/X11R6/lib -lX11" \
    MOTIFLIB="-L/usr/X11R6/lib -lXm -lXt -lX11"
```

or the X way, with the X installation's own `imake` rules (on AIX, with `/usr/vac/bin`
on `PATH`):

```sh
cd frontend/x11 && xmkmf -a && make         # both
cd frontend/x11/xlib && xmkmf && make       # x2048 alone, without Motif
```

Both take the usual X options (`-display`, `-geometry`; `x2048` also `-fn` for its text
font, `xm2048` everything Xt takes) and `-mono`, besides `-u`, `-s`, `-r` and `-l`. As
resources: `x2048.geometry`, `x2048.font`, `x2048.mono: true`; `XM2048*undo: true`,
`XM2048*colors: game`, `desktop` or `mono`, `XM2048*extended: false`, `XM2048*size: 5`;
`xm2048`'s Options > Save Options writes its settings to `~/.xm2089` (resources, over
those in `~/.Xdefaults`, under the command line). Windows can be resized. They play
in the original game's colors where the display has them (past 2048, greens as in the
later mobile versions, then blues and violets of our own), and in black and white
otherwise (`c` switches). The keys are the terminal frontends' (`?` lists them), the
best scores are kept in the same
`~/.2089`, and quitting prints the command that carries on the game.

#### On the CDE desktop

`make install-cde` puts `xm2048` on the CDE desktop as if it came with it: an action
and icons, so that 2048 is in Application Manager (in a Games group) and saved games
(`*.2089`) open from File Manager, and a help volume, built with CDE's `dthelptag`, for
Help > Overview. The game being played is saved with the session when you log out, and
comes back when you log in. For yourself (in `~/.dt`):

```sh
make x11 install install-cde PREFIX=$HOME
```

or for every user, as root: `make x11 install install-cde DTDIR=/etc/dt/appconfig DTLANG=/C`.
With `NAME`, give it to both: the action runs `xm$(NAME)`.
Then choose Reload Actions and Reload Applications in Application Manager's
Desktop_Tools, or log out and in again.

### Windows CE

`frontend/wince` is 2048 for Windows CE 2.0 and later, made for the half-VGA (640 x
240) screens of handheld PCs such as the HP 620LX. Full screen, the board fills the
screen above the taskbar, with tiles as wide as the screen makes them, and a panel
beside it holds a command bar (Game and Options menus, a button to float the board,
? and X), the score, the best score, the moves, and New and Size buttons. The command bar's button (or Options > Floating Window, or `f`) puts the
board in a small window of its own instead, with square tiles, and the score, OK and
X in its caption. You can drag that window about over other programs, and keep it on
top of them with Options > Always on Top. Its OK (or `f`) brings it back to full
screen.

Play with the arrow keys (or the terminal frontends' keys), or drag the stylus
across the board. Alt+tap the board, or press Space, for the menu. The game, the options and the best score for each
size are kept in the registry (`HKEY_CURRENT_USER\Software\2089`), so 2048 carries
on where it left off. Tiles are raised out of the board with CE's own 3D
edges, in shades of their colors, as `xm2048`'s are with Motif's: the original's
colors, and past 2048 ours. Grey screens get black and white (Options > Black and
White, or `c`).

Build it with Visual C++ 6.0 and the Windows CE Toolkit, with the H/PC 2.0 SDK:

1. Copy `2089.c`, `2089.h`, `rng89.c`, `rng89.h` and `frontend/wince` to the
   build machine, keeping them where they are relative to each other.
2. Open `frontend\wince\2048.dsw`, and choose the configuration for the device:
   `Win32 (WCE SH3) Release` for SH3 machines (the HP 620LX), `Win32 (WCE MIPS)
   Release` for MIPS ones, or `Win32 (WCE x86em)` for the emulator.
3. Build, and copy `2048.exe` (for SH3, from `WCESH3Rel`) to the device.

Game numbers and save strings are left out of the CE build unless
`frontend/wince/resource.h` sets `W89_SHARE` to 1. Then the Game menu also has Game
Number... (each new game's number; the same number deals the same tiles) and Copy Game
and Paste Game, which carry a game to and from the other 2089 programs as a save
string through the clipboard.
Undo is left out too unless `W89_UNDO` is 1: then Options > Allow Undo turns it on,
and Game > Undo, an Undo button on the panel and `u` take back the last move.

To make an installer instead, put the SH3 build at
`frontend/wince/bin/VERSION/sh3/2048.exe` and run `make wincedist` (Python 3; `make
wincedist CABCPU=mips` for `bin/VERSION/mips`). That gives two files in
`frontend/wince/bin/VERSION`:

- `2089-VERSION-hpc-sh3.cab`: tap it on the device, and it installs 2048 in
  `\Program Files\2048`, with shortcuts on the desktop and in Start > Programs >
  Games, and lists it in Control Panel > Remove Programs to take it all away again.
- `2089-VERSION-hpc-sh3.zip`: `2048.exe` alone (and the license), to copy to a card
  or anywhere else and run from there.

`make cab` makes the cabinet only. `dist/wince/mkcab.py` builds it, and `mkcab.py
dump` shows what any CE cabinet holds and would install.

`make strict-wince` compiles the frontend against desktop Win32 headers with
mingw-w64 (`i686-w64-mingw32-gcc`) as a check on C89 and types. It says nothing
about what Windows CE has, so only the CE build is a real test.

## Other C implementations of 2048

There's much prior art inspiring 2089, which is far from the first attempt to implement this game in C, though it is perhaps the first attempt at an explicitly "universal" implementation capable of supporting multiple platforms, interfaces and compilers. A few other projects include:

- [2048.c](https://github.com/mevdschee/2048.c): A C99 console implementation targeting Linux, that has also been successfully used as the basis for a [Palm OS](https://github.com/nizovn/2048.prc) version
- [2048-cli](https://github.com/tiehuis/2048-cli): Another Linux console implementation with both plain VT and ncurses frontends
- [libretro-2048](https://github.com/libretro/libretro-2048): A port of 2048 to [libretro](https://www.libretro.com/index.php/api/)

2089 uses no code from these projects, unless explicitly noted.
