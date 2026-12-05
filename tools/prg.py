#!/usr/bin/env python3
"""GEMDOS .PRG library: the header and DRI relocation parsers, the OS trap names and a 68000
instruction decoder.

Stdlib only. The one PRG parser of the workspace: the oracle's loader, prg_relayout, port_names and
the splice writer all read a program through it, and the splice's call-site walk decodes instructions
with `decode()`. Its priority is the *correct instruction length* (the 68000 effective-address
extension-word rules), pinned by tools/recreate_kit/test/test_prg_decode.py; longwords in the
relocation table are printed relocated to the load base.

The listing a reconstruction is read from is Ghidra's (`listing.asm`, ghidra_scripts/ExportListing.java):
it follows the analysis, so data inside code never desynchronises it, and it carries the names.
"""
import struct

HEADER_LEN = 28   # GEMDOS .PRG header; a file offset is an image offset plus this
# magic, text, data, bss, symbol-table lengths, reserved, program flags, absflag.
PRG_HEADER_FORMAT = ">HIIIIIIH"

# --- GEMDOS (trap #1) / BIOS (#13) / XBIOS (#14) function names -----------------
GEMDOS = {
    0x00: "Pterm0", 0x01: "Cconin", 0x02: "Cconout", 0x09: "Cconws", 0x0A: "Cconrs",
    0x10: "Cconos", 0x20: "Super", 0x2F: "Fgetdta", 0x30: "Sversion", 0x39: "Dcreate",
    0x3A: "Ddelete", 0x3B: "Dsetpath", 0x3C: "Fcreate", 0x3D: "Fopen", 0x3E: "Fclose",
    0x3F: "Fread", 0x40: "Fwrite", 0x41: "Fdelete", 0x42: "Fseek", 0x43: "Fattrib",
    0x47: "Dgetpath", 0x48: "Malloc", 0x49: "Mfree", 0x4A: "Mshrink", 0x4B: "Pexec",
    0x4C: "Pterm", 0x4E: "Fsfirst", 0x4F: "Fsnext", 0x56: "Frename",
}
BIOS = {0x00: "Getmpb", 0x01: "Bconstat", 0x02: "Bconin", 0x03: "Bconout",
        0x04: "Rwabs", 0x05: "Setexc", 0x06: "Tickcal", 0x07: "Getbpb",
        0x08: "Bcostat", 0x09: "Mediach", 0x0A: "Drvmap", 0x0B: "Kbshift"}
# Key = the XBIOS opcode NUMBER. TOS references print these in DECIMAL (Dosound 32, Vsync 37,
# Supexec 38) — convert before writing the key here. The original table pasted several decimal
# numbers straight in as hex literals (0x20 "Supexec", when 0x20 = 32 = Dosound), which mislabelled
# Joust's whole sound layer until the body reads caught it — see docs/tos-os-calls.md's warning.
# Hand-mirrored in AtariOsTrapAnnotate.java; change both together.
XBIOS = {0x00: "Initmous", 0x02: "Physbase", 0x03: "Logbase", 0x04: "Getrez",
         0x05: "Setscreen", 0x06: "Setpalette", 0x07: "Setcolor", 0x08: "Floprd",
         0x09: "Flopwr", 0x0E: "Iorec", 0x0F: "Rsconf", 0x11: "Random",
         0x14: "Scrdmp", 0x18: "Bioskeys", 0x19: "Ikbdws", 0x1C: "Giaccess",
         0x1F: "Xbtimer", 0x20: "Dosound", 0x21: "Setprt", 0x22: "Kbdvbase",
         0x25: "Vsync", 0x26: "Supexec", 0x27: "Puntaes"}
TRAPVEC = {1: ("GEMDOS", GEMDOS), 13: ("BIOS", BIOS), 14: ("XBIOS", XBIOS)}


def rd16(d, p): return struct.unpack(">H", d[p:p + 2])[0]
def rd32(d, p): return struct.unpack(">I", d[p:p + 4])[0]
def s16(x): return x - 0x10000 if x & 0x8000 else x
def s8(x): return x - 0x100 if x & 0x80 else x


def parse_header(d):
    magic, tlen, dlen, blen, slen, res, flags, absf = struct.unpack(
        PRG_HEADER_FORMAT, d[:HEADER_LEN])
    return dict(magic=magic, tlen=tlen, dlen=dlen, blen=blen, slen=slen,
                flags=flags, absf=absf, sym_off=28 + tlen + dlen,
                reloc_off=28 + tlen + dlen + slen)


# DRI relocation stream: after the first fixup offset (a longword), one byte per step.
# RELOC_SKIP is the trap — it advances the cursor and fixes up NOTHING, and a parser that adds a
# fixup for it corrupts one longword every RELOC_SKIP_BYTES. That bug shipped in
# tools/ghidra_scripts/PrgLoader.java and silently corrupted every project's Ghidra DB; see
# docs/binary-formats.md. This function is the canonical implementation the Java one mirrors, and
# tools/recreate_kit/test/test_reloc_table.py pins the two together.
RELOC_END = 0
RELOC_SKIP = 1
RELOC_SKIP_BYTES = 254


def parse_reloc(d, h):
    """Return set of image offsets (relative to text base = 0) needing relocation.

    Only ONE shape here is "no relocations": ABSFLAG set (header +26), which says the linker
    emitted no table at all — see docs/binary-formats.md. A file that ends before the table's
    first fixup longword is TRUNCATED, and that raises: the differential oracle's loader
    (tools/recreate_kit/oracle/loader.py) has no note to read, so a returned empty set would make
    it load such a .PRG unrelocated and run it wrong, silently. Interactive callers that still
    want a listing catch the ValueError themselves (see main). `absf` is read with .get so a
    caller may pass the minimal header the reloc-stream tests build.
    """
    off = h["reloc_off"]
    if h.get("absf"):
        return set()
    if off + 4 > len(d):
        raise ValueError("truncated reloc table: %d byte(s) at offset 0x%x, 4 needed for the "
                         "first fixup" % (max(0, len(d) - off), off))
    first = rd32(d, off)
    off += 4
    if first == 0:
        return set()
    fixes = {first}
    cur = first
    while off < len(d):
        b = d[off]; off += 1
        if b == RELOC_END:
            break
        if b == RELOC_SKIP:
            cur += RELOC_SKIP_BYTES          # a gap wider than a byte, NOT a fixup
        else:
            cur += b
            fixes.add(cur)
    return fixes


# --- effective-address decoding: returns (text, extra_bytes_consumed) -----------
EA_AN = 1  # ea mode field 001 = "An direct"; illegal for many ops, which makes it a decode tell


def _reloc_long(d, p, fixes, base):
    """Read the longword at file offset `p`, relocated when the relocation table lists it.

    The DRI table fixes up longwords by IMAGE offset and does not care what the longword MEANS:
    it may be a pointer in data, an absolute-long operand, or an instruction's 32-bit IMMEDIATE
    field (`move.l #ptr,10(a2)`, `pea`, `cmpi.l #ptr`). The GEMDOS loader adds the load base to
    every one of them, so printing the stored value is one load base short of the address the
    program will really use. `fixes` is None when the caller has no table, and `base` 0 makes
    this a no-op — a listing without --base still shows the file's raw longwords.
    """
    value = rd32(d, p)
    if fixes is not None and (p - HEADER_LEN) in fixes:
        value = (value + base) & 0xffffffff
    return value


def _brief_index(ext):
    """The index register of a 68000 brief extension word: bit 15 D/A, 14-12 the register, 11 the size."""
    return "%s%d.%s" % ("a" if ext & 0x8000 else "d", (ext >> 12) & 7, "l" if ext & 0x800 else "w")


def _brief_disp(ext):
    return "%d" % s8(ext & 0xff)


def _ea(d, p, mode, reg, size, pc_after_op, fixes=None, base=0):
    """Render one effective address. `fixes`/`base` relocate an abs.l or a long immediate
    the relocation table lists.
    """
    if mode == 0: return "d%d" % reg, 0
    if mode == 1: return "a%d" % reg, 0
    if mode == 2: return "(a%d)" % reg, 0
    if mode == 3: return "(a%d)+" % reg, 0
    if mode == 4: return "-(a%d)" % reg, 0
    if mode == 5: return "%d(a%d)" % (s16(rd16(d, p)), reg), 2
    if mode == 6:
        return "%s(a%d,%s)" % (_brief_disp(rd16(d, p)), reg, _brief_index(rd16(d, p))), 2
    if mode == 7:
        if reg == 0: return "$%x.w" % rd16(d, p), 2
        if reg == 1:
            # A longword in the relocation table holds a pointer stored TEXT-RELATIVE, which the
            # GEMDOS loader fixes up by adding the load base. Print what the instruction will
            # actually address at run time, so the operand agrees with the address column on the
            # left (and with names.txt) instead of being one load base short. disasm() still tags
            # the line `<RELOC ptr>`, which is what says the operand was adjusted.
            return "$%x.l" % _reloc_long(d, p, fixes, base), 4
        if reg == 2:
            disp = s16(rd16(d, p))
            return "$%x(pc)" % ((pc_after_op + disp) & 0xffffff), 2
        if reg == 3:
            ext = rd16(d, p)
            return "$%x(pc,%s)" % ((pc_after_op + s8(ext & 0xff)) & 0xffffff, _brief_index(ext)), 2
        if reg == 4:
            # A 32-bit immediate the relocation table lists is a POINTER assembled text-relative,
            # exactly like an abs.l operand, so it gets the same treatment — see _reloc_long.
            if size == 2: return "#$%x" % _reloc_long(d, p, fixes, base), 4
            return "#$%x" % (rd16(d, p) & (0xff if size == 0 else 0xffff)), 2
    return "?", 0


# MOVE to/from SR and CCR: (format, reads_a_source). Line 4 with the size field 11, which is why
# they fall outside the CLR/NEG/NOT/TST table whose `size == 3` arm drops through to `dc.w`.
SR_MOVES = {0x40c0: ("move.w sr,%s", False), 0x44c0: ("move.w %s,ccr", True),
            0x46c0: ("move.w %s,sr", True)}
# Which mode-7 registers each direction accepts. A DESTINATION must be alterable, so it takes only
# the two absolutes; a SOURCE may also be pc-relative or immediate. (Mode 1, An, is illegal for both
# and is refused separately — an An operand here is the mis-decode tell the opcode sweep hunts for.)
SR_DEST_MODES = (0, 1)              # abs.w, abs.l
SR_SOURCE_MODES = (0, 1, 2, 3, 4)   # ...plus d16(pc), idx(pc), immediate

SZC = {0: ".b", 1: ".w", 2: ".l"}
# In lines 9/B/D, opmode 011/111 is the "<ea> -> An, word/long" form (SUBA/CMPA/ADDA).
# Lines 8 and C have no such form — the 68000 cannot OR/AND into an address register — so
# there those two opmodes are the word-size divide/multiply, "<ea> -> Dn" with a .w source.
# Any decoder printing "and.w #imm,a0" is emitting an instruction that does not exist.
MULDIV = {(8, 3): "divu", (8, 7): "divs", (0xc, 3): "mulu", (0xc, 7): "muls"}
# Same tell in line C's "Dn -> <ea>" opmodes: AND cannot target Dn or An either, so
# (line, opmode, ea-mode) triples that would decode as one of those are really EXG.
EXG_FORMS = {(0xc, 5, 0): "exg d%d,d%d", (0xc, 5, 1): "exg a%d,a%d", (0xc, 6, 1): "exg d%d,a%d"}
# ...and BELOW the EXG opmodes sits a whole FAMILY of two-register instructions that the
# "Dn -> <ea>" reading gets wrong: opmodes 100/101/110 with ea mode 000 (a register pair) or 001 (a
# memory pair) are ABCD/SBCD, ADDX/SUBX and CMPM. All are two bytes, exactly as the wrong reading
# is, so the sweep never desyncs -- these are mnemonic and OPERAND-ORDER bugs only.
#
# THE OPERAND ORDER IS THE HALF WITH NO TELL. Rx is bits 11-9 and Ry bits 2-0, and every one of
# these is written `<Ry>,<Rx>` with **Rx the DESTINATION** -- so `d101` is `addx.b d1,d0` (d0 += d1
# + X) where the old reading printed `add.b d0,d1` and named the wrong register as the target. The
# -(An) forms at least LOOK impossible (`and.b d1,a0` writes an address register, which the sweep in
# tools/recreate_kit/test/test_prg_decode.py catches); the REGISTER forms print as a perfectly ordinary
# `add.b d0,d1` and no automatic check can see them, which is why the reference encodings in that
# test pin the order explicitly. Missing the ABCD half cost two wrong routine NAMES in
# atari_reverse:projects/wonderboy/names.txt ($51ac's `abcd d1,d0` read as a mask) before the bytes were re-read.
PAIR_OPS = {0x8: "sbcd", 0x9: "subx", 0xb: "cmpm", 0xc: "abcd", 0xd: "addx"}
PAIR_BYTE_ONLY = (0x8, 0xc)      # SBCD/ABCD have no .w/.l: those opmodes are EXG (C) or illegal (8)
PAIR_EA_REGISTER, PAIR_EA_MEMORY = 0, 1


def pair_op(top, opmode, m, rx, ry):
    """ABCD/SBCD/ADDX/SUBX/CMPM, or None when (line, opmode, ea mode) is not one of them."""
    mn = PAIR_OPS.get(top)
    if mn is None or not 4 <= opmode <= 6 or m not in (PAIR_EA_REGISTER, PAIR_EA_MEMORY):
        return None
    if top in PAIR_BYTE_ONLY and opmode != 4:
        return None
    # CMPM has ONLY the postincrement form; line B's register encoding is an ordinary EOR.x Dn,Dn.
    if top == 0xb:
        return None if m != PAIR_EA_MEMORY else "cmpm%s (a%d)+,(a%d)+" % (SZC[opmode - 4], ry, rx)
    # The decimal pair are byte-only and are conventionally written with no size suffix at all.
    size = "" if top in PAIR_BYTE_ONLY else SZC[opmode - 4]
    if m == PAIR_EA_REGISTER:
        return "%s%s d%d,d%d" % (mn, size, ry, rx)
    return "%s%s -(a%d),-(a%d)" % (mn, size, ry, rx)
# Branch form: cc 0/1 = BRA/BSR. Scc/DBcc form: cc 0/1 = T/F (so DBcc 1 = DBRA).
CC = ["ra", "sr", "hi", "ls", "cc", "cs", "ne", "eq",
      "vc", "vs", "pl", "mi", "ge", "lt", "gt", "le"]
CC2 = ["t", "f", "hi", "ls", "cc", "cs", "ne", "eq",
       "vc", "vs", "pl", "mi", "ge", "lt", "gt", "le"]


def decode(d, p, base, fixes=None):
    """Decode one instruction at file offset p. Return (nbytes, text).

    `fixes` is the relocation table's image offsets (parse_reloc); pass it with a `base` to have
    absolute-long operands AND 32-bit immediates printed relocated. Omitted, operands print exactly
    as stored.
    """
    w = rd16(d, p)
    pc2 = base + (p - 28) + 2  # image address just past opcode word (for pc-relative)
    top = w >> 12

    def ea(d, p, mode, reg, size, pc_after_op):
        return _ea(d, p, mode, reg, size, pc_after_op, fixes, base)

    def two_ea(size, moff, mode, r):  # helper: render ea and add its length
        t, c = ea(d, p + 2, mode, r, size, pc2)
        return t, c

    # ---- MOVE / MOVEA ----
    if top in (1, 2, 3):
        size = {1: 0, 3: 1, 2: 2}[top]
        sm, sr = (w >> 3) & 7, w & 7
        dm, dr = (w >> 6) & 7, (w >> 9) & 7
        st, sc = ea(d, p + 2, sm, sr, size, pc2)
        dt, dc = ea(d, p + 2 + sc, dm, dr, size, pc2 + sc)
        mn = "movea" if dm == 1 else "move"
        return 2 + sc + dc, "%s%s %s,%s" % (mn, SZC[size], st, dt)

    # ---- MOVEQ ----
    if top == 7 and not (w & 0x0100):
        return 2, "moveq #$%x,d%d" % (w & 0xff, (w >> 9) & 7)

    # ---- Bcc / BRA / BSR ----
    if top == 6:
        cc, disp = (w >> 8) & 0xf, w & 0xff
        mn = "b" + CC[cc]
        if disp == 0:
            tgt = (pc2 + s16(rd16(d, p + 2))) & 0xffffff
            return 4, "%s.w $%x" % (mn, tgt)
        if disp == 0xff:
            tgt = (pc2 + struct.unpack(">i", d[p + 2:p + 6])[0]) & 0xffffff
            return 6, "%s.l $%x" % (mn, tgt)
        return 2, "%s.s $%x" % (mn, (pc2 + s8(disp)) & 0xffffff)

    # ---- line 0: immediate + bit ops ----
    if top == 0:
        imm_ops = {0x00: "ori", 0x02: "andi", 0x04: "subi",
                   0x06: "addi", 0x0a: "eori", 0x0c: "cmpi"}
        hi = (w >> 8) & 0xff
        if hi in imm_ops:
            size = (w >> 6) & 3
            m, r = (w >> 3) & 7, w & 7
            if size == 2:
                imm, ic = _reloc_long(d, p + 2, fixes, base), 4
            else:
                imm, ic = rd16(d, p + 2), 2
            t, c = ea(d, p + 2 + ic, m, r, size, pc2 + ic)
            return 2 + ic + c, "%s%s #$%x,%s" % (imm_ops[hi], SZC.get(size, "?"), imm, t)
        if hi == 0x08:  # static bit op: BTST/BCHG/BCLR/BSET #n
            bit = ((w >> 6) & 3)
            names = ["btst", "bchg", "bclr", "bset"]
            m, r = (w >> 3) & 7, w & 7
            n = rd16(d, p + 2)
            t, c = ea(d, p + 4, m, r, 0, pc2 + 2)
            return 4 + c, "%s #%d,%s" % (names[bit], n & 0xff, t)
        if (w & 0x0100):  # dynamic bit op with Dn -- or MOVEP, which shares this half of line 0
            opmode = (w >> 6) & 3
            m, r = (w >> 3) & 7, w & 7
            dn = (w >> 9) & 7
            if m == EA_AN:
                # Bit ops cannot address An, so mode 001 here is MOVEP <-> d16(Ay): a 16-bit
                # displacement follows, making it 4 bytes. Read as a 2-byte "btst d0,a0" it
                # both prints an impossible form and desyncs the sweep from there on.
                sz = ".l" if opmode & 1 else ".w"
                mem = "%d(a%d)" % (s16(rd16(d, p + 2)), r)
                if opmode & 2:  # opmode 110/111: register -> memory
                    return 4, "movep%s d%d,%s" % (sz, dn, mem)
                return 4, "movep%s %s,d%d" % (sz, mem, dn)
            names = ["btst", "bchg", "bclr", "bset"]
            t, c = ea(d, p + 2, m, r, 0, pc2)
            return 2 + c, "%s d%d,%s" % (names[opmode], dn, t)

    # ---- line 4: misc ----
    if top == 4:
        exact = {0x4e71: "nop", 0x4e75: "rts", 0x4e73: "rte", 0x4e77: "rtr",
                 0x4e70: "reset", 0x4e76: "trapv", 0x4afc: "illegal"}
        if w in exact:
            return 2, exact[w]
        if w == 0x4e72:  # STOP #imm
            return 4, "stop #$%x" % rd16(d, p + 2)
        if 0x4e40 <= w <= 0x4e4f:
            return 2, "trap #%d" % (w & 0xf)
        if 0x4e50 <= w <= 0x4e57:
            return 4, "link a%d,#$%x" % (w & 7, rd16(d, p + 2))
        if 0x4e58 <= w <= 0x4e5f:
            return 2, "unlk a%d" % (w & 7)
        if 0x4e60 <= w <= 0x4e67:
            return 2, "move a%d,usp" % (w & 7)
        if 0x4e68 <= w <= 0x4e6f:
            return 2, "move usp,a%d" % (w & 7)
        if (w & 0xffc0) == 0x4e80 or (w & 0xffc0) == 0x4ec0:
            mn = "jsr" if (w & 0xffc0) == 0x4e80 else "jmp"
            t, c = ea(d, p + 2, (w >> 3) & 7, w & 7, 2, pc2)
            return 2 + c, "%s %s" % (mn, t)
        # EXT
        if (w & 0xfff8) == 0x4880: return 2, "ext.w d%d" % (w & 7)
        if (w & 0xfff8) == 0x48c0: return 2, "ext.l d%d" % (w & 7)
        # MOVEM
        if (w & 0xfb80) == 0x4880:
            sz = ".l" if (w >> 6) & 1 else ".w"
            load = (w >> 10) & 1
            mask = rd16(d, p + 2)
            t, c = ea(d, p + 4, (w >> 3) & 7, w & 7, 2, pc2 + 2)
            if load:
                return 4 + c, "movem%s %s,#$%04x" % (sz, t, mask)
            return 4 + c, "movem%s #$%04x,%s" % (sz, mask, t)
        # SWAP / PEA
        if (w & 0xfff8) == 0x4840: return 2, "swap d%d" % (w & 7)
        if (w & 0xffc0) == 0x4840:
            t, c = ea(d, p + 2, (w >> 3) & 7, w & 7, 2, pc2)
            return 2 + c, "pea %s" % t
        # LEA
        if (w & 0xf1c0) == 0x41c0:
            t, c = ea(d, p + 2, (w >> 3) & 7, w & 7, 2, pc2)
            return 2 + c, "lea %s,a%d" % (t, (w >> 9) & 7)
        # MOVE to/from the status registers. Line 4 with the size field = 11, which is why they fall
        # past the CLR/NEG/NOT/TST table below — whose `size == 3` arm drops straight through to
        # `dc.w`. This is a LENGTH bug and not only a missing mnemonic: `move.w #$2700,sr` is FOUR
        # bytes, so a listing that reported two decoded the immediate as an instruction of its own
        # and desynced from there. Wonder Boy's `cold_start` ($400) opens with exactly that.
        # THE EA MUST BE GATED, and the first draft of this block did not gate it — which put a NEW
        # desync into data, the exact bug it was written to remove. `MOVE from SR` takes a DATA
        # ALTERABLE destination, so `$40fa`/`$40fb`/`$40fc` (d16-PC, indexed-PC, immediate) are not
        # instructions; ungated they consumed FOUR bytes where the old `dc.w` consumed two. `MOVE to
        # SR`/`to CCR` read a DATA source, so those three ARE legal there. Neither form accepts An.
        sr_form = SR_MOVES.get(w & 0xffc0)
        if sr_form is not None:
            mode, reg = (w >> 3) & 7, w & 7
            allowed = SR_SOURCE_MODES if sr_form[1] else SR_DEST_MODES
            if mode != EA_AN and (mode != 7 or reg in allowed):
                t, c = ea(d, p + 2, mode, reg, 1, pc2)
                return 2 + c, sr_form[0] % t
        # CLR/NEG/NEGX/NOT/TST + TAS
        onea = {0x40: "negx", 0x42: "clr", 0x44: "neg", 0x46: "not", 0x4a: "tst"}
        hi = (w >> 8) & 0xff
        if w == 0x4ac0 or ((w & 0xffc0) == 0x4ac0):
            t, c = ea(d, p + 2, (w >> 3) & 7, w & 7, 0, pc2)
            return 2 + c, "tas %s" % t
        if hi in onea:
            size = (w >> 6) & 3
            if size == 3:
                pass
            else:
                t, c = ea(d, p + 2, (w >> 3) & 7, w & 7, size, pc2)
                return 2 + c, "%s%s %s" % (onea[hi], SZC[size], t)

    # ---- line 5: ADDQ/SUBQ/Scc/DBcc ----
    if top == 5:
        if (w & 0x00c0) == 0x00c0:
            if (w & 0x0038) == 0x0008:  # DBcc
                tgt = (pc2 + s16(rd16(d, p + 2))) & 0xffffff
                return 4, "db%s d%d,$%x" % (CC2[(w >> 8) & 0xf], w & 7, tgt)
            t, c = ea(d, p + 2, (w >> 3) & 7, w & 7, 0, pc2)  # Scc
            return 2 + c, "s%s %s" % (CC2[(w >> 8) & 0xf], t)
        size = (w >> 6) & 3
        data = (w >> 9) & 7 or 8
        mn = "subq" if (w >> 8) & 1 else "addq"
        t, c = ea(d, p + 2, (w >> 3) & 7, w & 7, size, pc2)
        return 2 + c, "%s%s #%d,%s" % (mn, SZC[size], data, t)

    # ---- lines 8,9,B,C,D: OR/SUB/CMP-EOR/AND/ADD (+A forms) ----
    if top in (8, 9, 0xb, 0xc, 0xd):
        base_mn = {8: "or", 9: "sub", 0xb: "cmp", 0xc: "and", 0xd: "add"}[top]
        opmode = (w >> 6) & 7
        reg = (w >> 9) & 7
        m, r = (w >> 3) & 7, w & 7
        if opmode in (3, 7):
            muldiv = MULDIV.get((top, opmode))
            if muldiv:  # MULU/MULS/DIVU/DIVS: source is always word-sized, dest is Dn
                t, c = ea(d, p + 2, m, r, 1, pc2)
                return 2 + c, "%s.w %s,d%d" % (muldiv, t, reg)
            size = 1 if opmode == 3 else 2  # SUBA/CMPA/ADDA: <ea> -> An, word / long
            t, c = ea(d, p + 2, m, r, size, pc2)
            amn = {9: "suba", 0xb: "cmpa", 0xd: "adda"}[top]
            return 2 + c, "%s%s %s,a%d" % (amn, SZC[size], t, reg)
        if (top, opmode, m) in EXG_FORMS:  # EXG hides in AND's "Dn -> <ea>" opmodes
            return 2, EXG_FORMS[(top, opmode, m)] % (reg, r)
        pair = pair_op(top, opmode, m, reg, r)  # ...and the ADDX/SUBX/ABCD/SBCD/CMPM family below
        if pair:
            return 2, pair
        size = opmode & 3
        t, c = ea(d, p + 2, m, r, size, pc2)
        mn = "eor" if (top == 0xb and opmode >= 4) else base_mn
        if opmode < 3:  # ea -> Dn
            return 2 + c, "%s%s %s,d%d" % (mn, SZC[size], t, reg)
        return 2 + c, "%s%s d%d,%s" % (mn, SZC[size], reg, t)

    # ---- line E: shifts/rotates ----
    if top == 0xe:
        names = ["as", "ls", "rox", "ro"]
        if (w & 0x00c0) == 0x00c0:  # memory shift by 1
            t, c = ea(d, p + 2, (w >> 3) & 7, w & 7, 1, pc2)
            mn = names[(w >> 9) & 3] + ("l" if (w >> 8) & 1 else "r")
            return 2 + c, "%s.w %s" % (mn, t)
        mn = names[(w >> 3) & 3] + ("l" if (w >> 8) & 1 else "r")
        cnt = (w >> 9) & 7
        src = "#%d" % (cnt or 8) if not ((w >> 5) & 1) else "d%d" % cnt
        return 2, "%s%s %s,d%d" % (mn, SZC[(w >> 6) & 3], src, w & 7)

    # ---- line A / line F ----
    if top == 0xa: return 2, "dc.w $%04x  ; line-A" % w
    if top == 0xf: return 2, "dc.w $%04x  ; line-F" % w

    return 2, "dc.w $%04x" % w

