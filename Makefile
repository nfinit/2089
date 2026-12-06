# Makefile for 2089: POSIX make, any C89 compiler.
#
#   make                 build the text frontend and the tests, and the
#                        curses frontend if a curses library can be found
#   make text            the text frontend and the tests only
#   make curses          the curses frontend, without looking first
#   make x11             the X11 frontends: x2048 (Xlib only), and xm2048 if
#                        Motif can be found (make xlib, make motif: one each);
#                        make x11 X11INC=-I/usr/X11R6/include X11LIB="-L/usr/X11R6/lib -lX11"
#   make run             build, then play: the full program if it was built,
#                        else the text frontend (make run ARGS="-u -s 5")
#   make check           run the tests: the core's and the frontends' shared code
#   make install         install 2048 (and x2048 and xm2048, if built) in
#                        $(PREFIX)/bin, their manual pages in $(PREFIX)/man/man6:
#                        make x11 install PREFIX=$HOME; NAME=2089 installs
#                        them as 2089, x2089 and xm2089 instead (see below)
#   make install-cde     put xm2048 on the CDE desktop (see below)
#   make bindist         a binary distribution for AIX (see below)
#   make wincedist       a Windows CE cabinet and zip (see below; make cab: the cabinet)
#   make CC=c89 CFLAGS=-O
#
# Developer checks (gcc): make strict, make strict-x11, make strict-wince

CC     = cc
CFLAGS = -O
CURSES = -lcurses
X11INC =
X11LIB = -lX11
MOTIFLIB = -lXm -lXt -lX11
PREFIX = /usr/local
BINDIR = $(PREFIX)/bin
MANDIR = $(PREFIX)/man
NAME   = 2048

CORE = 2089.o rng89.o
FRONT = frontend/common.o frontend/text/text.o

# Sources outside the top directory include "2089.h" with no path, so that
# every platform's build can say where it is (-I here).

# Look for a curses that links (CURSES first, then common alternatives),
# then build the curses frontend with it, or say why not.  Only the probe
# decides: errors in the curses frontend itself still stop the build.
CANDIDATES = "$(CURSES)" "-lncurses" "-lncurses -ltinfo" "-lcurses -ltermcap"

all: text
	@lib=; tried=; for l in $(CANDIDATES); do \
	    tried="$$tried [$$l]"; \
	    if $(CC) $(CFLAGS) -o frontend/curses/probe frontend/curses/probe.c $$l \
	        >/dev/null 2>&1; then lib=$$l; break; fi; \
	done; rm -f frontend/curses/probe; \
	if test -n "$$lib"; then \
	    $(MAKE) CC="$(CC)" CFLAGS="$(CFLAGS)" CURSES="$$lib" curses; \
	else \
	    echo "2089: no curses library found; tried$$tried."; \
	    echo "2089: built the text frontend only; for curses, name the library:"; \
	    echo "2089:     make CURSES='-L/some/lib -lcurses'"; \
	fi

text: frontend/text/2048 test/t89test test/front test/replay

2089.o: 2089.c 2089.h rng89.h
	$(CC) $(CFLAGS) -c 2089.c

rng89.o: rng89.c rng89.h
	$(CC) $(CFLAGS) -c rng89.c

frontend/common.o: frontend/common.c frontend/common.h 2089.h
	$(CC) $(CFLAGS) -I. -c -o $@ frontend/common.c

frontend/text/text.o: frontend/text/text.c frontend/common.h 2089.h
	$(CC) $(CFLAGS) -I. -Ifrontend -c -o $@ frontend/text/text.c

# The program is frontend/main.c: plain, it is the text frontend; with
# T89_CURSES and curses.c it plays full screen, with line mode to fall back on.
frontend/text/2048: frontend/main.c frontend/common.h 2089.h $(CORE) $(FRONT)
	$(CC) $(CFLAGS) -I. -Ifrontend -o $@ frontend/main.c $(FRONT) $(CORE)

curses: frontend/curses/2048

# Play whichever program was built.  "|| :" keeps make quiet when a game
# ends with a non-zero status (an interrupt, a bad save string).
ARGS =
run: all
	@if test -x frontend/curses/2048; then frontend/curses/2048 $(ARGS); \
	else frontend/text/2048 $(ARGS); fi || :

frontend/curses/2048: frontend/main.c frontend/curses/curses.c frontend/common.h 2089.h \
		$(CORE) $(FRONT)
	$(CC) $(CFLAGS) -DT89_CURSES -I. -Ifrontend -o $@ frontend/main.c \
	    frontend/curses/curses.c $(FRONT) $(CORE) $(CURSES)

# The X frontends share the board (frontend/x11/xboard.c).  Motif is looked
# for as curses is: only the probe decides.
XBOARD = frontend/x11/xboard.c frontend/x11/xboard.h frontend/common.h 2089.h \
	$(CORE) frontend/common.o
XFLAGS = $(X11INC) -I. -Ifrontend -Ifrontend/x11

x11: xlib
	@if $(CC) $(CFLAGS) $(X11INC) -o frontend/x11/motif/probe frontend/x11/motif/probe.c \
	    $(MOTIFLIB) >/dev/null 2>&1; then \
	    rm -f frontend/x11/motif/probe; \
	    $(MAKE) CC="$(CC)" CFLAGS="$(CFLAGS)" X11INC="$(X11INC)" MOTIFLIB="$(MOTIFLIB)" motif; \
	else \
	    rm -f frontend/x11/motif/probe; \
	    echo "2089: no Motif found (tried $(MOTIFLIB)); built x2048 only."; \
	    echo "2089: for xm2048, name it: make x11 MOTIFLIB='-L/some/lib -lXm -lXt -lX11'"; \
	fi

xlib: frontend/x11/xlib/x2048

motif: frontend/x11/motif/xm2048

frontend/x11/xlib/x2048: frontend/x11/xlib/xlib.c $(XBOARD)
	$(CC) $(CFLAGS) $(XFLAGS) -o $@ frontend/x11/xlib/xlib.c frontend/x11/xboard.c \
	    frontend/common.o $(CORE) $(X11LIB)

frontend/x11/motif/xm2048: frontend/x11/motif/motif.c $(XBOARD)
	$(CC) $(CFLAGS) $(XFLAGS) -o $@ frontend/x11/motif/motif.c frontend/x11/xboard.c \
	    frontend/common.o $(CORE) $(MOTIFLIB)

test/t89test: test/test.c 2089.h $(CORE)
	$(CC) $(CFLAGS) -I. -o $@ test/test.c $(CORE)

test/front: test/front.c frontend/common.h 2089.h frontend/common.o $(CORE)
	$(CC) $(CFLAGS) -I. -Ifrontend -o $@ test/front.c frontend/common.o $(CORE)

test/replay: test/replay.c 2089.h $(CORE)
	$(CC) $(CFLAGS) -I. -o $@ test/replay.c $(CORE)

# The programs are 2048, x2048 and xm2048, after the game; NAME names them
# otherwise, where another 2048 is installed already (make install NAME=2089
# installs 2089, x2089 and xm2089).  The programs take their names from how
# they're run, and the manual pages from their line .ds Gn, which sed sets.
# $(NAME) is the full program if it was built, else the text frontend.  The
# old copy is removed first: some systems (AIX) won't overwrite a program
# that's running.  DESTDIR is for packaging: the files go there, under
# BINDIR and MANDIR.  The manual pages are -man source, which man formats
# itself.
GN = sed 's/^\.ds Gn .*/.ds Gn $(NAME)/'

install: all
	mkdir -p $(DESTDIR)$(BINDIR) $(DESTDIR)$(MANDIR)/man6
	$(GN) man/2048.6 > $(DESTDIR)$(MANDIR)/man6/$(NAME).6
	chmod 644 $(DESTDIR)$(MANDIR)/man6/$(NAME).6
	rm -f $(DESTDIR)$(BINDIR)/$(NAME)
	if test -x frontend/curses/2048; then cp frontend/curses/2048 $(DESTDIR)$(BINDIR)/$(NAME); \
	else cp frontend/text/2048 $(DESTDIR)$(BINDIR)/$(NAME); fi
	chmod 755 $(DESTDIR)$(BINDIR)/$(NAME)
	for p in xlib/x motif/xm; do \
	    x=`basename $$p`; b=$${x}$(NAME); \
	    if test -x frontend/x11/$${p}2048; then rm -f $(DESTDIR)$(BINDIR)/$$b && \
	        cp frontend/x11/$${p}2048 $(DESTDIR)$(BINDIR)/$$b && \
	        chmod 755 $(DESTDIR)$(BINDIR)/$$b && \
	        $(GN) man/$${x}2048.6 > $(DESTDIR)$(MANDIR)/man6/$$b.6 && \
	        chmod 644 $(DESTDIR)$(MANDIR)/man6/$$b.6 || exit 1; fi; \
	done

check: test/t89test test/front
	test/t89test
	test/front

# Slow (about a minute): compare 1000 games with an independent Python model.
oracle: test/replay
	python3 test/oracle.py test/replay 1000

# Every warning gcc has for C89, and a freestanding core with no undefined
# symbols at any optimisation level (it must not call the C library; note
# that some compilers still call their own helpers for division etc.).
STRICT = -std=c89 -pedantic -Wall -Wextra -Wconversion -Wshadow \
	-Wstrict-prototypes -Wmissing-prototypes -Werror
strict:
	for o in -O0 -O2 -O3 -Os; do \
	    for f in 2089 rng89; do \
	        gcc $(STRICT) $$o -ffreestanding -fno-builtin -c $$f.c -o /tmp/$$f-strict.o \
	        && test -z "`nm -u /tmp/$$f-strict.o | grep -v r89_`" \
	        || { nm -u /tmp/$$f-strict.o; exit 1; }; \
	    done; \
	done
	@# C89 promises only 6 significant, case-blind characters in external
	@# names: the core's, and the frontends' with them.
	for f in frontend/main frontend/common frontend/text/text frontend/curses/curses; do \
	    gcc $(STRICT) -DT89_CURSES -I. -Ifrontend -c $$f.c -o /tmp/2089-`basename $$f`.o \
	    || exit 1; \
	done
	@d=`nm -g --defined-only /tmp/2089-strict.o /tmp/rng89-strict.o | awk 'NF == 3 {print tolower(substr($$3,1,6))}' | sort | uniq -d`; \
	test -z "$$d" || { echo "external names clash in 6 characters: $$d"; exit 1; }
	@d=`nm -g --defined-only /tmp/2089-strict.o /tmp/rng89-strict.o /tmp/2089-main.o \
	    /tmp/2089-common.o /tmp/2089-text.o /tmp/2089-curses.o \
	    | awk 'NF == 3 {print tolower(substr($$3,1,6))}' | sort | uniq -d`; \
	test -z "$$d" || { echo "external names clash in 6 characters: $$d"; exit 1; }
	gcc $(STRICT) -I. -Ifrontend -o /tmp/2089-text frontend/main.c \
	    frontend/text/text.c frontend/common.c 2089.c rng89.c
	gcc $(STRICT) -DT89_CURSES -I. -Ifrontend -o /tmp/2089-curses frontend/main.c \
	    frontend/curses/curses.c frontend/text/text.c frontend/common.c 2089.c rng89.c $(CURSES)
	gcc -std=c89 -pedantic -Wall -Wextra -Werror -I. -o /tmp/2089-test test/test.c 2089.c rng89.c
	gcc -std=c89 -pedantic -Wall -Wextra -Werror -I. -o /tmp/2089-replay test/replay.c 2089.c rng89.c
	gcc $(STRICT) -I. -Ifrontend -o /tmp/2089-front test/front.c frontend/common.c 2089.c rng89.c
	/tmp/2089-test
	/tmp/2089-front

# xm2048 on the CDE desktop: the action and icons that put 2048 in
# Application Manager (a Games group) and open saved games from File Manager,
# and the help volume (built with CDE's dthelptag).  For yourself, in
# ~/.dt; for everyone, as root:
#     make install-cde DTDIR=/etc/dt/appconfig DTLANG=/C
# The action runs $(BINDIR)/xm$(NAME), so install that too (make install,
# with the same NAME).  The icons are 2048.l.pm and so on; the action file
# (2089.dt, which also has the saved-game type, *.2089) and the help volume
# keep the project's name.
# Then choose Reload Actions and Reload Applications in Application
# Manager's Desktop_Tools (or log out and in).
DTDIR = $(HOME)/.dt
DTLANG =
CDE = frontend/x11/motif/cde
DTHELPTAG = /usr/dt/bin/dthelptag

install-cde:
	mkdir -p $(DESTDIR)$(DTDIR)/types$(DTLANG) $(DESTDIR)$(DTDIR)/icons$(DTLANG) \
	    $(DESTDIR)$(DTDIR)/help$(DTLANG) $(DESTDIR)$(DTDIR)/appmanager$(DTLANG)/Games
	sed -e 's|@BINDIR@|$(BINDIR)|g' -e 's|@NAME@|$(NAME)|g' $(CDE)/types/2089.dt \
	    > $(DESTDIR)$(DTDIR)/types$(DTLANG)/2089.dt
	cp $(CDE)/icons/2048.l.pm $(CDE)/icons/2048.m.pm $(CDE)/icons/2048.t.pm \
	    $(DESTDIR)$(DTDIR)/icons$(DTLANG)/
	cd $(CDE)/help && PATH=/usr/dt/bin:$$PATH $(DTHELPTAG) 2089 >/dev/null
	cp $(CDE)/help/2089.sdl $(DESTDIR)$(DTDIR)/help$(DTLANG)/2089.sdl
	cd $(CDE)/help && PATH=/usr/dt/bin:$$PATH $(DTHELPTAG) -clean 2089 >/dev/null
	rm -f $(DESTDIR)$(DTDIR)/appmanager$(DTLANG)/Games/Xm2048
	echo '# 2048: runs the Xm2048 action' > $(DESTDIR)$(DTDIR)/appmanager$(DTLANG)/Games/Xm2048
	chmod 755 $(DESTDIR)$(DTDIR)/appmanager$(DTLANG)/Games/Xm2048
	cd $(DESTDIR)$(DTDIR) && chmod 644 types$(DTLANG)/2089.dt icons$(DTLANG)/2048.?.pm \
	    help$(DTLANG)/2089.sdl

# A binary distribution for AIX: 2089-VERSION-PLATFORM.tar.Z, holding the
# three programs (stripped), their manual pages, the CDE files with the help
# volume already built, and dist/aix's README and install.sh.  Build all
# three programs first, on the oldest AIX it's for:
#     make CC=/usr/vac/bin/c89 && make CC=/usr/vac/bin/c89 x11 bindist
PLATFORM = aix4.3.3-ppc

bindist:
	@for p in frontend/curses/2048 frontend/x11/xlib/x2048 frontend/x11/motif/xm2048; do \
	    test -x $$p || { echo "2089: bindist needs $$p: make, then make x11"; exit 1; }; done
	v=`sed -n 's/^#define T89_VERSION "\(.*\)"/\1/p' 2089.h`; d=2089-$$v-$(PLATFORM); \
	rm -rf $$d $$d.tar $$d.tar.Z && \
	mkdir -p $$d/bin $$d/man/man6 $$d/cde/types $$d/cde/icons $$d/cde/help \
	    $$d/cde/appmanager && \
	cp frontend/curses/2048 frontend/x11/xlib/x2048 frontend/x11/motif/xm2048 $$d/bin/ && \
	strip $$d/bin/2048 $$d/bin/x2048 $$d/bin/xm2048 && \
	cp man/2048.6 man/x2048.6 man/xm2048.6 $$d/man/man6/ && \
	cp $(CDE)/types/2089.dt $$d/cde/types/ && \
	cp $(CDE)/icons/2048.l.pm $(CDE)/icons/2048.m.pm $(CDE)/icons/2048.t.pm $$d/cde/icons/ && \
	(cd $(CDE)/help && PATH=/usr/dt/bin:$$PATH $(DTHELPTAG) 2089 >/dev/null) && \
	cp $(CDE)/help/2089.sdl $$d/cde/help/ && \
	(cd $(CDE)/help && PATH=/usr/dt/bin:$$PATH $(DTHELPTAG) -clean 2089 >/dev/null) && \
	echo '# 2048: runs the Xm2048 action' > $$d/cde/appmanager/Xm2048 && \
	sed -e "s/@VERSION@/$$v/" dist/aix/README > $$d/README && \
	cp LICENSE dist/aix/install.sh $$d/ && \
	chmod 755 $$d/bin/* $$d/install.sh $$d/cde/appmanager/Xm2048 && \
	chmod 644 $$d/README $$d/LICENSE $$d/man/man6/* $$d/cde/types/* $$d/cde/icons/* \
	    $$d/cde/help/* && \
	tar -cf $$d.tar $$d && compress $$d.tar && rm -rf $$d && ls -l $$d.tar.Z

# A Windows CE installation cabinet, which installs 2048 in \Program Files\2048
# with shortcuts on the desktop and in Programs > Games when it is tapped on the
# device, and a zip of the program alone, to copy anywhere.  Release builds from
# VC++ and the Windows CE Toolkit (see README.md) go in
# frontend/wince/bin/VERSION/CPU/2048.exe (sh3, mips); then
#     make wincedist            (or make wincedist CABCPU=mips)
# makes 2089-VERSION-hpc-CPU.cab and .zip in frontend/wince/bin/VERSION; make cab
# makes the cabinet only.  python3 dist/wince/mkcab.py dump FILE.cab shows what
# any CE cabinet installs.
PYTHON = python3
WINCEBIN = frontend/wince/bin
CABCPU = sh3

cab:
	@v=`sed -n 's/^#define T89_VERSION "\(.*\)"/\1/p' 2089.h`; \
	exe=$(WINCEBIN)/$$v/$(CABCPU)/2048.exe; \
	test -f $$exe || { echo "2089: make cab needs $$exe, built with the CE Toolkit"; exit 1; }; \
	echo $(PYTHON) dist/wince/mkcab.py build --cpu $(CABCPU) -o $(WINCEBIN)/$$v/2089-$$v-hpc-$(CABCPU).cab $$exe; \
	$(PYTHON) dist/wince/mkcab.py build --cpu $(CABCPU) -o $(WINCEBIN)/$$v/2089-$$v-hpc-$(CABCPU).cab $$exe

# The zip: 2048.exe and LICENSE.txt (CRLF), nothing else.
wincedist: cab
	@v=`sed -n 's/^#define T89_VERSION "\(.*\)"/\1/p' 2089.h`; \
	d=$(WINCEBIN)/$$v/$(CABCPU); z=$(WINCEBIN)/$$v/2089-$$v-hpc-$(CABCPU).zip; \
	sed 's/$$/\r/' LICENSE > $$d/LICENSE.txt && rm -f $$z && \
	$(PYTHON) -m zipfile -c $$z $$d/2048.exe $$d/LICENSE.txt && \
	$(PYTHON) -m zipfile -l $$z && ls -l $(WINCEBIN)/$$v

# The X11 frontends under the same warnings (needs the X and Motif headers).
strict-x11:
	gcc $(STRICT) $(XFLAGS) -o /tmp/2089-xlib frontend/x11/xlib/xlib.c \
	    frontend/x11/xboard.c frontend/common.c 2089.c rng89.c $(X11LIB)
	gcc $(STRICT) $(XFLAGS) -o /tmp/2089-motif frontend/x11/motif/motif.c \
	    frontend/x11/xboard.c frontend/common.c 2089.c rng89.c $(MOTIFLIB)

# The Windows CE frontend under the same warnings, against desktop Win32
# headers (mingw-w64): C89 and types only, with W89_SHARE and W89_UNDO
# both off (the default) and both on (see frontend/wince/resource.h).  The
# CE build is 2048.dsp, with VC++ and the Windows CE Toolkit (see README.md).
WINCC = i686-w64-mingw32-gcc
WINRC = i686-w64-mingw32-windres
strict-wince:
	$(WINCC) $(STRICT) -DUNICODE -D_UNICODE -include frontend/wince/cecheck.h \
	    -I. -Ifrontend/wince -c frontend/wince/wince.c -o /tmp/2089-wince.o
	$(WINRC) -Ifrontend/wince frontend/wince/wince.rc -o /tmp/2089-wince-rc.o
	$(WINCC) $(STRICT) -DUNICODE -D_UNICODE -DW89_SHARE=1 -DW89_UNDO=1 \
	    -include frontend/wince/cecheck.h \
	    -I. -Ifrontend/wince -c frontend/wince/wince.c -o /tmp/2089-wince-all.o
	$(WINRC) -DW89_SHARE=1 -DW89_UNDO=1 -Ifrontend/wince frontend/wince/wince.rc \
	    -o /tmp/2089-wince-all-rc.o

clean:
	rm -f $(CORE) $(FRONT) frontend/text/2048 frontend/curses/2048 frontend/curses/probe \
	    frontend/x11/xlib/x2048 frontend/x11/motif/xm2048 frontend/x11/motif/probe test/t89test test/front test/replay
