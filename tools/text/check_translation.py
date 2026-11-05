#!/usr/bin/env python3
"""check_translation.py - is the English substitution exactly the sidecar's doing?

The translation is a host-side rewrite of the picture, so "it looks right" is
not a gate: a name can be right on one screen and wrong on another, a run can
be left in Japanese and nobody notices on the two frames somebody looked at,
and a stale line can land on a screen the game has moved on from. What can be
checked is the *exact* claim the unit makes, frame by frame, against a run of
the same vector in Japanese:

    the English CIRAM is the Japanese CIRAM with the sidecar's entries
    applied, byte for byte, and nothing else.

That is a simulation of `sdb_text_frame_end()` (src/sdb_text.c) over the
Japanese log: for each entry, in file order, if the Japanese cells at its
(row, col) hash to its `len:crc32`, write its English there and zero the rest
of the run; otherwise leave the cells alone. The result is compared to the
English log's CIRAM, so a write the sidecar does not declare, a declared write
that did not land, a wrong cell, and a stale line are all one failure.

CPU RAM is the same test over the `@<ram>` addresses (the match HUD's buffers,
which the game copies back over the nametable). A poke is reported as
`deferred` when the English run left the buffer in Japanese: the unit pokes the
buffer only while the *nametable* still holds the Japanese, so a frame where
the game redrew its buffer between two nametable copies is a one-frame lag, not
a bug -- but it must be rare and the nametable must already be English, which
is checked.

Cycles, palette and OAM must be identical: the substitution is presentation,
and any of those moving means the guest changed.

    python3 tools/text/check_translation.py JA.bin EN.bin [--sidecar FILE]

Both logs are `nes_game ... --frame-log FILE` output (CYCFRAME-v2) of the same
input vector: JA from the Japanese build with no `--language`, EN from the same
binary with `--language english`. Exit 0 pass, 1 fail, 2 measured nothing.
"""
import argparse
import binascii
import pathlib
import re
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / "widescreen"))
import cycframe  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parents[2]
DEFAULT_SIDECAR = ROOT / "text" / "sdb_text_jp_en.txt"

#: `NT <nt> <row> <col> [@<ram>] = <len>:<crc32> | <English>`
LINE_RE = re.compile(r"^NT (\d+)\s+(\d+)\s+(\d+)(?:\s+@(\w+))? = (\d+):([0-9a-f]+) \| (.*)$")

#: How many deferred buffer pokes are printed before the rest are counted only.
MAX_REPORTED = 20


def latin(c):
    """The tile index the unit writes for an ASCII character.

    The sidecar's English is ASCII, the nametable holds tile indices: the font
    patch puts A-Z at 0xD0-0xE9, 0-9 at 0xEA-0xF3 and `- . : ?` and space at
    0xF4-0xF8 (src/sdb_text.c, sdb_text_latin). A simulation that compared the
    ASCII would be comparing the wrong alphabet and report every translated
    cell as wrong, which is exactly what the first version of this tool did.
    """
    if "A" <= c <= "Z":
        return 0xD0 + (ord(c) - ord("A"))
    if "a" <= c <= "z":
        return 0xD0 + (ord(c) - ord("a"))
    if "0" <= c <= "9":
        return 0xEA + (ord(c) - ord("0"))
    return {"-": 0xF4, ".": 0xF5, ":": 0xF6, "?": 0xF7, " ": 0xF8,
            "(": 0x1F, ")": 0x2F}.get(c, 0)


class Entry:
    __slots__ = ("nt", "row", "col", "ram", "n", "crc", "en", "text")

    def __init__(self, nt, row, col, ram, n, crc, en):
        self.nt, self.row, self.col = nt, row, col
        self.ram, self.n, self.crc = ram, n, crc
        self.text = en
        self.en = bytes(latin(c) for c in en)

    @property
    def span(self):
        return max(self.n, len(self.en))

    @property
    def off(self):
        return self.nt * 1024 + self.row * 32 + self.col


def load_sidecar(path):
    entries = []
    for lineno, line in enumerate(path.read_text().splitlines(), 1):
        if not line or line.startswith("#"):
            continue
        m = LINE_RE.match(line)
        if not m:
            sys.exit("%s:%d: not a sidecar line: %r" % (path, lineno, line))
        entries.append(Entry(int(m.group(1)), int(m.group(2)), int(m.group(3)),
                             int(m.group(4), 16) if m.group(4) else None,
                             int(m.group(5)), int(m.group(6), 16), m.group(7)))
    if not entries:
        sys.exit("%s: no entries" % path)
    return entries


def crc32(buf):
    return binascii.crc32(bytes(buf)) & 0xFFFFFFFF


def apply_entries(entries, ciram, ram, expect):
    """Simulate one frame of sdb_text_frame_end().

    `ciram` is the Japanese frame's nametable and is not modified: the writes go
    into `expect`, a bytearray of the CIRAM we require the English run to show.
    `ram` is the Japanese frame's CPU RAM; `ram_expect` collects the buffers we
    require, keyed by address, so a later entry cannot silently overwrite an
    earlier one's claim.
    """
    ram_expect = {}
    for e in entries:
        off = e.off
        span = e.span
        if off + span > len(expect):
            continue
        if crc32(ciram[off:off + e.n]) != e.crc:
            continue
        expect[off:off + span] = e.en + bytes(span - len(e.en))
        if e.ram is not None and e.ram + span <= len(ram):
            ram_expect[e.ram] = (span, e.en, e)
    return ram_expect


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("ja", help="--frame-log of the Japanese run")
    ap.add_argument("en", help="--frame-log of the English run")
    ap.add_argument("--sidecar", default=str(DEFAULT_SIDECAR))
    ap.add_argument("--quiet", action="store_true", help="summary only")
    args = ap.parse_args(argv)

    entries = load_sidecar(pathlib.Path(args.sidecar))
    print("sidecar: %d entries" % len(entries))

    want = ("frame", "cycles", "palette", "oam", "ram", "ciram")
    frames = 0
    ciram_written = 0
    ciram_changed = 0
    ram_changed = 0
    deferred = 0
    fails = []
    reported = 0

    ja_iter = cycframe.records(args.ja, want=want)
    en_iter = cycframe.records(args.en, want=want)

    while True:
        ja = next(ja_iter, None)
        en = next(en_iter, None)
        if ja is None and en is None:
            break
        if ja is None or en is None:
            fails.append("logs differ in length: %s ended first"
                         % ("ja" if ja is None else "en"))
            break
        frames += 1

        if ja.frame != en.frame:
            fails.append("f%d: the logs are not on the same frame (en f%d)"
                         % (ja.frame, en.frame))
            break
        if ja.cycles != en.cycles:
            fails.append("f%d: cycles %d vs %d" % (ja.frame, ja.cycles, en.cycles))
        if bytes(ja.palette) != bytes(en.palette):
            fails.append("f%d: palette differs" % ja.frame)
        if bytes(ja.oam) != bytes(en.oam):
            fails.append("f%d: OAM differs" % ja.frame)

        ja_ciram = bytes(ja.ciram)
        en_ciram = bytes(en.ciram)
        expect = bytearray(ja_ciram)
        ram_expect = apply_entries(entries, ja_ciram, bytes(ja.ram), expect)

        ciram_written += sum(1 for i in range(len(expect)) if expect[i] != ja_ciram[i])

        if bytes(expect) != en_ciram:
            bad = [i for i in range(len(expect)) if expect[i] != en_ciram[i]]
            ciram_changed += len(bad)
            if len(fails) < 60:
                sample = ", ".join("r%d c%d want %02x got %02x"
                                   % (i // 32, i % 32, expect[i], en_ciram[i])
                                   for i in bad[:6])
                fails.append("f%d: CIRAM %d cell(s) off the simulation: %s"
                             % (ja.frame, len(bad), sample))

        en_ram = bytes(en.ram)
        ja_ram = bytes(ja.ram)
        if en_ram != ja_ram:
            for i in range(min(len(ja_ram), len(en_ram))):
                if ja_ram[i] == en_ram[i]:
                    continue
                ram_changed += 1
                hit = next((v for addr, v in ram_expect.items()
                            if addr <= i < addr + v[0]), None)
                if hit is None:
                    if len(fails) < MAX_REPORTED * 4:
                        fails.append("f%d: RAM %04x changed %02x -> %02x, no entry "
                                     "declares it"
                                     % (ja.frame, i, ja_ram[i], en_ram[i]))
                    continue
                span, english, e = hit
                want_byte = english[i - e.ram] if i - e.ram < len(english) else 0
                if en_ram[i] == want_byte:
                    continue
                if en_ram[i] == ja_ram[i]:
                    continue
                deferred += 1
                if reported < MAX_REPORTED and not args.quiet:
                    print("  f%d: RAM %04x is %02x, expected %02x (%s) -- "
                          "the buffer was not poked this frame"
                          % (ja.frame, i, en_ram[i], want_byte, e.text))
                    reported += 1

        # A buffer left in Japanese is only acceptable while the nametable it
        # feeds is already English: otherwise the Japanese is on the screen.
        for addr, (span, english, e) in ram_expect.items():
            held = en_ram[addr:addr + span]
            if held == english + bytes(span - len(english)):
                continue
            off = e.off
            if en_ciram[off:off + span] != english + bytes(span - len(english)):
                fails.append("f%d: %s buffer @%04x is Japanese and the nametable "
                             "is not English" % (ja.frame, e.text, addr))

    if frames == 0:
        print("nothing compared: no frames in either log", file=sys.stderr)
        return 2

    print("%d frames compared; %d CIRAM cells and %d RAM bytes differ from the "
          "Japanese run" % (frames, ciram_changed, ram_changed))
    print("cells the sidecar declares as written: %d (%.1f per frame)"
          % (ciram_written, ciram_written / frames))
    print("deferred buffer pokes: %d" % deferred)
    if fails:
        for f in fails[:MAX_REPORTED]:
            print("FAIL %s" % f)
        if len(fails) > MAX_REPORTED:
            print("FAIL ... %d more" % (len(fails) - MAX_REPORTED))
        print("FAIL: %d problem(s) over %d frames" % (len(fails), frames))
        return 1
    print("PASS: the English run is the Japanese run with the sidecar applied")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
