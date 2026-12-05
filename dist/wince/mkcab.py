#!/usr/bin/env python3
"""
mkcab.py - build a Windows CE installation cabinet (.cab) for 2048, the
2089 project's CE frontend, or decode one.

    mkcab.py build [-o OUT] [--cpu sh3|mips|any|N] [--version V] EXE
    mkcab.py dump CAB

build wraps EXE (2048.exe, built for the H/PC with VC++ and the Windows CE
Toolkit) in a cabinet that the device installs by itself: tap it in
Explorer.  It puts

    \\Program Files\\2048\\2048.exe
    \\Windows\\Desktop\\2048.lnk            (the desktop)
    \\Windows\\Programs\\Games\\2048.lnk    (Start, Programs, Games)

and lists 2048 in Control Panel's Remove Programs, which takes all three
away again.  dump prints what any CE cabinet holds and would install: its
files, then the setup file (.000) decoded.

This is what Microsoft's CAB Wizard (cabwiz.exe) makes from an .inf file,
written from the format as cabextract documents it
(https://www.cabextract.org.uk/wince_cab_format/) and as pocketpc-cab
(Shaun Jackman, 2006) writes it.  A CE cabinet is an ordinary Microsoft
cabinet holding a setup file, NAME.000, which says what to install where,
and each file to install, named by number (NAME.001 on).  The setup file
is the same from CE 2.0 on, as far as is known.

Python 3, standard library only.

Author: Claude Opus 5.5 (claude-opus-5-5), November 2026.
MIT License; see LICENSE.
"""

import argparse
import os
import struct
import sys
import time
import zlib

APP = "2048"                    # what the device shows and installs
DIST = "2089"                   # the project: the cabinet's own name
PROVIDER = "NFINIT systems"

# Processor types, as GetSystemInfo gives them on CE (and the setup file
# names them).  sh3 is what CAB Wizard's .inf files call SH3.
CPUS = {"any": 0, "sh3": 10003, "mips": 4000}
CPUNAMES = {0: "any", 103: "SHx SH3", 104: "SHx SH4", 386: "Intel 386",
            486: "Intel 486", 586: "Intel Pentium", 2577: "StrongARM",
            4000: "MIPS R4000", 10003: "Hitachi SH3", 10004: "Hitachi SH3E",
            10005: "Hitachi SH4", 70001: "ARM 7TDMI"}

# CE versions it installs on: 2.0 to 6.99, any build (CAB Wizard's
# defaults above the minimum).
VERSIONS = (2, 0, 6, 99, 0, 0xE0000000)

# The standard directories, %CE1% to %CE17%, on an H/PC.
CEDIRS = {1: r"\Program Files", 2: r"\Windows", 3: r"\Windows\Desktop",
          4: r"\Windows\StartUp", 5: r"\My Documents",
          6: r"\Program Files\Accessories", 7: r"\Program Files\Communications",
          8: r"\Program Files\Games", 9: r"\Program Files\Pocket Outlook",
          10: r"\Program Files\Office", 11: r"\Windows\Programs",
          12: r"\Windows\Programs\Accessories",
          13: r"\Windows\Programs\Communications",
          14: r"\Windows\Programs\Games", 15: r"\Windows\Fonts",
          16: r"\Windows\Recent", 17: r"\Windows\Favorites"}

DESKTOP = 3
GAMES = 14


def padded(s):
    """An ASCII string, its NUL, and NULs to a multiple of 4 bytes."""
    b = s.encode("ascii") + b"\0"
    return b + b"\0" * (-len(b) % 4)


def ids(seq):
    """A list of 16-bit string IDs, ended with 0."""
    return b"".join(struct.pack("<H", i) for i in list(seq) + [0])


# The setup file (.000).


def setup(app, provider, cpu, exename):
    """
    The setup file for one program: exename in %CE1%\\app, with a shortcut
    named app on the desktop and in Programs\\Games.
    """
    strings = ["%CE1%", app, app + ".lnk"]      # string IDs 1, 2, 3
    dirs = [(1, [1, 2])]                        # %CE1%\app
    files = [(1, 1, 0, exename)]                # file 1, in dir 1, no flags
    links = [(1, DESKTOP, 1, [3]), (2, GAMES, 1, [3])]  # id, base, file, name

    body = []
    off = 100

    def part(data):
        nonlocal off
        start = off
        body.append(data)
        off += len(data)
        return start

    appb, provb = padded(app), padded(provider)
    appoff = part(appb)
    provoff = part(provb)
    unsoff = part(b"")
    stroff = part(b"".join(struct.pack("<HH", i + 1, len(padded(s))) + padded(s)
                           for i, s in enumerate(strings)))
    diroff = part(b"".join(struct.pack("<HH", d, 2 * (len(spec) + 1)) + ids(spec)
                           for d, spec in dirs))
    fileoff = part(b"".join(struct.pack("<HHHIH", f, d, f, flags, len(padded(n)))
                            + padded(n) for f, d, flags, n in files))
    hiveoff = part(b"")
    keyoff = part(b"")
    linkoff = part(b"".join(struct.pack("<HHHHHH", l, 0, base, target, 1,
                                        2 * (len(spec) + 1)) + ids(spec)
                            for l, base, target, spec in links))

    head = b"MSCE" + struct.pack(
        "<11I6H6I8H", 0, off, 0, 1, cpu, *VERSIONS,
        len(strings), len(dirs), len(files), 0, 0, len(links),
        stroff, diroff, fileoff, hiveoff, keyoff, linkoff,
        appoff, len(appb), provoff, len(provb), unsoff, 0, 0, 0)
    assert len(head) == 100
    return head + b"".join(body)


# The cabinet: one folder, stored (not compressed), as CE cabinets
# usually are.

BLOCK = 32768


def checksum(data, seed=0):
    """The cabinet's CFDATA checksum (as cabextract computes it)."""
    n = len(data) & ~3
    for (w,) in struct.iter_unpack("<I", data[:n]):
        seed ^= w
    ul = 0
    for b in data[n:]:
        ul = (ul << 8) | b
    return seed ^ ul


def dostime(t):
    tm = time.localtime(t)
    return (((tm.tm_year - 1980) << 9) | (tm.tm_mon << 5) | tm.tm_mday,
            (tm.tm_hour << 11) | (tm.tm_min << 5) | (tm.tm_sec // 2))


def cabinet(entries, when):
    """A cabinet holding entries, a list of (name, data), in that order."""
    date, tod = dostime(when)
    stream = b"".join(data for _, data in entries)
    blocks = [stream[i:i + BLOCK] for i in range(0, len(stream), BLOCK)] or [b""]

    cffiles = b""
    pos = 0
    for name, data in entries:
        cffiles += struct.pack("<IIHHHH", len(data), pos, 0, date, tod, 0x20)
        cffiles += name.encode("ascii") + b"\0"
        pos += len(data)

    head = 36 + 8                       # CFHEADER, one CFFOLDER
    datastart = head + len(cffiles)
    cfdata = b""
    for blk in blocks:
        sizes = struct.pack("<HH", len(blk), len(blk))
        cfdata += struct.pack("<I", checksum(sizes, checksum(blk))) + sizes + blk
    total = datastart + len(cfdata)

    return (b"MSCF" + struct.pack("<IIIIIBBHHHHH", 0, total, 0, head, 0, 3, 1,
                                  1, len(entries), 0, 0x2089, 0)
            + struct.pack("<IHH", datastart, len(blocks), 0)
            + cffiles + cfdata)


def cabname(name, number):
    """A file's name in the cabinet: 8 characters, then its number."""
    stem = os.path.splitext(os.path.basename(name))[0].replace(" ", "")[:8]
    return "%s.%03d" % (stem.rjust(8, "0"), number)


def build(args):
    with open(args.exe, "rb") as f:
        exe = f.read()
    if exe[:2] != b"MZ":
        sys.exit("mkcab: %s is not a Windows program" % args.exe)
    cpu = CPUS.get(args.cpu)
    if cpu is None:
        cpu = int(args.cpu, 0)
    out = args.output or "%s-%s-hpc-%s.cab" % (DIST, args.version, args.cpu)
    when = int(os.environ.get("SOURCE_DATE_EPOCH", os.stat(args.exe).st_mtime))

    data000 = setup(APP, PROVIDER, cpu, APP + ".exe")
    # The setup file first, then the rest in descending order of number.
    cab = cabinet([(cabname(APP, 0), data000), (cabname(APP, 1), exe)], when)
    with open(out, "wb") as f:
        f.write(cab)
    print("%s: %d bytes, %s %s for %s, from %s"
          % (out, len(cab), PROVIDER, APP, CPUNAMES.get(cpu, cpu), args.exe))


# Decoding.


def readcab(cab):
    """The files in a cabinet, as a list of (name, data)."""
    if cab[:4] != b"MSCF":
        sys.exit("mkcab: not a cabinet")
    (_, total, _, coff, _, vmin, vmaj, nfolders, nfiles, flags, _, icab
     ) = struct.unpack_from("<IIIIIBBHHHHH", cab, 4)
    pos = 36
    reserve = (0, 0, 0)
    if flags & 4:
        hres, fres, dres = struct.unpack_from("<HBB", cab, pos)
        pos += 4 + hres
        reserve = (hres, fres, dres)
    if flags & 3:
        sys.exit("mkcab: a cabinet in a set; not handled")
    folders = []
    for _ in range(nfolders):
        start, nblocks, comp = struct.unpack_from("<IHH", cab, pos)
        folders.append(folderdata(cab, start, nblocks, comp, reserve[2]))
        pos += 8 + reserve[1]
    files = []
    pos = coff
    for _ in range(nfiles):
        size, off, folder, date, tod, attr = struct.unpack_from("<IIHHHH", cab, pos)
        end = cab.index(b"\0", pos + 16)
        name = cab[pos + 16:end].decode("latin-1")
        files.append((name, folders[folder][off:off + size], attr))
        pos = end + 1
    return files


def folderdata(cab, pos, nblocks, comp, dres):
    out = b""
    for _ in range(nblocks):
        csum, clen, ulen = struct.unpack_from("<IHH", cab, pos)
        pos += 8 + dres
        blk = cab[pos:pos + clen]
        if csum and checksum(cab[pos - 4 - dres:pos - dres], checksum(blk)) != csum:
            sys.exit("mkcab: bad checksum at offset %d" % pos)
        pos += clen
        if comp & 15 == 0:
            out += blk
        elif comp & 15 == 1:
            if blk[:2] != b"CK":
                sys.exit("mkcab: bad MSZIP block")
            d = zlib.decompressobj(-15, zdict=out[-32768:]) if out else zlib.decompressobj(-15)
            out += d.decompress(blk[2:]) + d.flush()
        else:
            sys.exit("mkcab: compression type %d not handled" % (comp & 15))
    return out


def dump(args):
    with open(args.cab, "rb") as f:
        files = readcab(f.read())
    print("%-14s %8s  attr" % ("file", "bytes"))
    for name, data, attr in files:
        print("%-14s %8d  %04x" % (name, len(data), attr))
    setups = [d for n, d, _ in files if n.endswith(".000")]
    if not setups:
        sys.exit("mkcab: no .000 file: not a CE installation cabinet")
    print()
    decode(setups[0])


def decode(s):
    if s[:4] != b"MSCE":
        sys.exit("mkcab: the .000 file isn't a CE setup file")
    h = struct.unpack_from("<11I6H6I8H", s, 4)
    (u4, length, u12, u16, cpu, vmin, vmn, vmax, vmx, bmin, bmax) = h[:11]
    counts, offs = h[11:17], h[17:23]
    appoff, applen, provoff, provlen, unsoff, unslen, u96, u98 = h[23:]

    def text(off, n):
        return s[off:off + n].split(b"\0")[0].decode("latin-1")

    print("setup file: %d bytes (header says %d); unknowns %d %d %d %d %d"
          % (len(s), length, u4, u12, u16, u96, u98))
    print("app %r, provider %r" % (text(appoff, applen), text(provoff, provlen)))
    print("cpu %d (%s); CE %d.%d to %d.%d, builds %d to %#x"
          % (cpu, CPUNAMES.get(cpu, "?"), vmin, vmn, vmax, vmx, bmin, bmax))
    if unslen:
        print("unsupported: %s" % [x.decode("latin-1")
                                  for x in s[unsoff:unsoff + unslen].split(b"\0") if x])

    def entries(sec, fixed):
        pos = offs[sec]
        for _ in range(counts[sec]):
            f = struct.unpack_from(fixed, s, pos)
            pos += struct.calcsize(fixed)
            yield f, s[pos:pos + f[-1]]
            pos += f[-1]

    def idlist(b):
        out = []
        for (i,) in struct.iter_unpack("<H", b[:len(b) & ~1]):
            if i == 0:
                break
            out.append(i)
        return out

    strings = {}
    for (i, n), b in entries(0, "<HH"):
        strings[i] = b.split(b"\0")[0].decode("latin-1")
    path = lambda spec: "\\".join(strings.get(i, "?%d" % i) for i in spec)
    print("strings: %s" % ", ".join("%d %r" % kv for kv in sorted(strings.items())))
    dirs = {}
    for (d, n), b in entries(1, "<HH"):
        dirs[d] = path(idlist(b))
        print("dir %d: %s   (string ids %s, %d bytes)" % (d, dirs[d], idlist(b), n))
    names = {}
    for (f, d, u, flags, n), b in entries(2, "<HHHIH"):
        names[f] = b.split(b"\0")[0].decode("latin-1")
        print("file %d: %s\\%s   (flags %#010x, unknown %d)"
              % (f, dirs.get(d, "?dir%d" % d), names[f], flags, u))
    hives = {}
    for (i, root, u, n), b in entries(3, "<HHHH"):
        hives[i] = "%s\\%s" % ({1: "HKCR", 2: "HKCU", 3: "HKLM", 4: "HKU"}.get(root, "?"),
                               path(idlist(b)))
        print("hive %d: %s" % (i, hives[i]))
    for (i, hive, subst, kind, n), b in entries(4, "<HHHIH"):
        name, _, data = b.partition(b"\0")
        print("key %d: %s, %r, type %#010x, %r%s" % (i, hives.get(hive, "?"),
              name.decode("latin-1"), kind, data, " (substituted)" if subst else ""))
    for (i, u, base, target, kind, n), b in entries(5, "<HHHHHH"):
        where = CEDIRS.get(base, "%%CE%d%%" % base) if base else "%InstallDir%"
        what = names.get(target, "?file%d" % target) if kind else dirs.get(target, "?dir")
        print("link %d: %s\\%s -> %s   (unknown %d, string ids %s, %d bytes)"
              % (i, where, path(idlist(b)), what, u, idlist(b), n))


def main():
    p = argparse.ArgumentParser(description="Build or decode a Windows CE cabinet.")
    sub = p.add_subparsers(dest="cmd")
    b = sub.add_parser("build", help="a cabinet that installs EXE")
    b.add_argument("exe")
    b.add_argument("-o", "--output")
    b.add_argument("--cpu", default="sh3", help="sh3 (default), mips, any, or a number")
    b.add_argument("--version", default="dev", help="for the default output name")
    d = sub.add_parser("dump", help="what a CE cabinet holds")
    d.add_argument("cab")
    args = p.parse_args()
    if args.cmd == "build":
        build(args)
    elif args.cmd == "dump":
        dump(args)
    else:
        p.print_help()
        sys.exit(2)


if __name__ == "__main__":
    main()
