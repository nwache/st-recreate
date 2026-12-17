#!/usr/bin/env python3
"""What the release program holds when the terrain buffer asks for its memory, measured in Hatari, and what that
leaves on a 520 ST (STATUS.md "Memory on a 512 KB machine").

    python3 atari/release/memory_check.py      # exit status: 0 measured and the buffer taken, 1 measured and not
                                               # taken, 2 no measurement (the run failed: the message says where)

build/release/FULL.PRG (make release; its symbols from build/release/release.elf, which another release.py --out
build overwrites) on smoke.py's machine: an ST, 1 MB, EmuTOS (EmuTOS cannot run the game in 512 KB), PROBLEM2 loaded
as smoke.py loads it. Two breakpoints in take_buffer (src/map_buffer.c), each after a call: gemdos_malloc_largest's
answer, the largest free block, with the TOS's memory bounds (_membot, _memtop); then tos_malloc's (inlined: the call of
fmp_gemdos), the buffer's address (0: not taken), when the program asks for it.

What it derives (STATUS.md gives the same figures with the same caveats):
- the program's hold: everything between the bounds outside the largest free block -- its TPA, the game's Mallocs,
  and also any other free fragment and what the TOS allocated for the process (its environment): an upper bound;
- the original's: the same less the two programs' TPA difference (the PRG headers), on the ground that the C makes
  the original's Mallocs (the game's own allocation calls, by the source; the original is not run here). GEMDOS calls
  are traced into the log (--trace gemdos) for a look at them;
- a 520 ST's room: RAM_520ST below its screen, less TOS 1.04's own (TOS104_AUTO_START, a reported figure, not
  measured here: no original ROM).
"""
import struct
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "splice"))
import smoke                                                        # noqa: E402
import blit_bench                                                   # noqa: E402
from hatari_headless import HeadlessSession, action_file            # noqa: E402

# copies of the C's (the verdict is read from the program; these only explain it)
BUFFER_BYTES = 512 * 256 // 2                    # src/map_buffer.c: 512 x 256 pixels, four planes
MEMORY_RESERVE = 128 * 1024                      # ...the free memory the buffer must leave
CRT0_STACK_BYTES = 0x2100                        # src/crt0.c: kept past the BSS by the Mshrink (stack and basepage)
PRG_HEADER = ">HIII"                             # magic, text, data, BSS lengths
SYSVARS, SYSVARS_BYTES = 0x400, 0x40             # the system variables read, _membot and _memtop among them
MEMBOT, MEMTOP = 0x432, 0x436                    # _membot, _memtop: the TOS's free memory bounds
RAM_520ST = 0x78000                              # a 520 ST's screen at the top of its 512 KB
TOS104_AUTO_START = 0xAA56                       # TOS 1.04's first free byte for an AUTO program (a forum report)
DEADLINE_SECONDS = 120
POLL_SECONDS = 1
LONG = 4
TAKEN, NOT_TAKEN, NO_MEASUREMENT = 0, 1, 2       # the exit statuses


class Failed(Exception):
    """the run gave no measurement"""


def tpa(prg):
    """the program's memory after crt0's Mshrink: its text, data, BSS and the stack and basepage kept past them"""
    _, text, data, bss = struct.unpack_from(PRG_HEADER, prg.read_bytes())
    return text + data + bss + CRT0_STACK_BYTES


def after_call_in(symbols, function, callee):
    """the one place in `function` where a call of `callee` returns (it must be the only one: else another
    function's call, or none, would be measured)"""
    if function not in symbols:
        raise Failed(f"no {function} in release.elf (inlined?)")
    start = symbols[function]
    end = min((address for address in symbols.values() if address > start), default=None)
    sites = [pc for pc in blit_bench.exits(callee) if start < pc and (end is None or pc < end)]
    if len(sites) != 1:
        raise Failed(f"{function} calls {callee} {len(sites)} times, not once")
    return sites[0]


def measure():
    """(the largest free block, _membot, _memtop, the buffer's address) when take_buffer asks; Failed otherwise"""
    smoke.OUT = smoke.PROJECT / "out" / "memory_check"
    work = smoke.OUT / "st"
    drive = smoke.stage_drive("st", smoke.RELEASE_PRG)
    argv = smoke.hatari_command() + ["--harddrive", str(drive), "--trace", "gemdos"]
    log = work / "hatari.log"
    session = HeadlessSession(argv, log_path=log, fifo_path=work / "hatari.fifo", work_dir=work / "work")
    try:
        base = smoke.wait_for_load(session, smoke.RELEASE_PRG)
        if base is None:
            raise Failed("the program never appeared in RAM")
        symbols = smoke.c_symbols("release")

        def at(symbol):
            return smoke.runtime(base, symbols[symbol])

        menu = smoke.arm_marker(session, "menu", at("select_poll"))
        if not smoke.press_until(session, None, [menu], "waiting for the main menu"):
            raise Failed("the main menu never came")
        session.wait(smoke.MENU_SETTLE_SECONDS)
        asked = after_call_in(symbols, "take_buffer", "gemdos_malloc_largest")
        got = after_call_in(symbols, "take_buffer", "fmp_gemdos")   # tos_malloc, inlined: the trap's wrapper
        sysvars, malloced = session.work / "sysvars.bin", session.work / "malloced.bin"
        for path in (sysvars, malloced):
            path.unlink(missing_ok=True)
        session.arm(f"b pc = ${smoke.runtime(base, asked):x} :once :quiet "
                    + action_file(session.work, "largest.txt", "e d0", f"savebin {sysvars} ${SYSVARS:x} ${SYSVARS_BYTES:x}"))
        session.arm(f"b pc = ${smoke.runtime(base, got):x} :once :quiet "
                    + action_file(session.work, "malloced.txt", "e d0", f"savebin {malloced} $0 $2"))
        blit_bench.load_problem2(session, at)
        deadline = time.monotonic() + DEADLINE_SECONDS
        while not sysvars.exists() and time.monotonic() < deadline:
            session.require_alive("waiting for the terrain buffer's request")
            session.wait(POLL_SECONDS)
        if not sysvars.exists():
            raise Failed("the terrain buffer's request was never reached")
        session.wait(POLL_SECONDS)                   # the evaluations' lines flushed to the log
    finally:
        session.close()
    faults = smoke.program_faults(log)
    if faults:
        raise Failed("the program faulted: " + "; ".join(faults[:3]))
    lines = log.read_bytes().decode(errors="replace").splitlines()      # the run's only evaluations are these two
    evaluated = [int(m.group(1)) for m in map(blit_bench.EVALUATED.match, lines) if m]
    if not evaluated:
        raise Failed("the breakpoint fired, but its evaluation of d0 is not in the log")
    raw = sysvars.read_bytes()
    membot, memtop = (int.from_bytes(raw[a - SYSVARS:a - SYSVARS + LONG], "big") for a in (MEMBOT, MEMTOP))
    buffer = evaluated[1] if malloced.exists() and len(evaluated) > 1 else 0   # no Malloc: not taken
    return evaluated[0], membot, memtop, buffer


def main():
    if not smoke.RELEASE_PRG.exists():
        print(f"no {smoke.RELEASE_PRG}: make release first")
        return NO_MEASUREMENT
    try:
        free, membot, memtop, buffer = measure()
    except Failed as failure:
        print(failure)
        return NO_MEASUREMENT
    holds = memtop - membot - free
    release_tpa, original_tpa = tpa(smoke.RELEASE_PRG), tpa(smoke.ORIGINAL_PRG)
    original_holds = holds - (release_tpa - original_tpa)
    wanted = BUFFER_BYTES + MEMORY_RESERVE
    print(f"this machine: _membot {membot:#x}, _memtop {memtop:#x}; the largest free block {free:,} bytes; the buffer"
          f" {f'taken at {buffer:#x}' if buffer else 'NOT taken'} (it wants {wanted:,} free)")
    print(f"the release program holds at most {holds:,} bytes (its TPA {release_tpa:,}, the rest {holds - release_tpa:,});"
          f" the original, by the TPAs' difference, {original_holds:,} (its TPA {original_tpa:,})")
    room = RAM_520ST - TOS104_AUTO_START
    for name, held in (("release", holds), ("original", original_holds)):
        print(f"a 520 ST under TOS 1.04 from AUTO ({room:,} bytes, a reported figure): the {name} program"
              f" {'leaves' if room >= held else 'lacks'} {abs(room - held):,} bytes")
    needs = membot + holds + wanted + (smoke.ST_RAM_BYTES - memtop)
    print(f"the release's buffer (never on a 520 ST) is taken from about {needs:,} bytes of RAM with this TOS")
    return TAKEN if buffer else NOT_TAKEN


if __name__ == "__main__":
    sys.exit(main())
