#!/usr/bin/env python3
"""The release build's STE extras checked in Hatari (include/ste.h, STATUS.md "The STE's DMA sound").

    python3 atari/release/ste_check.py      # exit status 0 = every check passed

Four boots of build/release/FULL.PRG (smoke.py's machine and helpers, the machine type changed):
  1. a plain ST: nothing detected (ste_present 0), and V, C, X change nothing (ste_enabled stays 0);
  2. a Mega ST: the blitter alone; C changes nothing, X switches the blitter alone;
  3. an STE: both detected and on; the keys' state logic, a key at a time -- V flips the blitter, C the DMA sound, X
     turns both on from a mixed or an off state and both off from both on -- colour 0 flashing red or green and put
     back; then, in a name field on the set-up screen, V C X typed as letters (the name "VCX", the state unchanged);
  4. an STE playing the intro's music (F1), timed from start_music: the DMA's control register playing while the DMA
     sound is on and stopped while it is off, through C and X switches, and the recording without 50 ms of silence
     from just before each switch to a second after it (each hands the sound over without a gap). Only there: the
     music has rests of its own, 50 ms of silence in the original too (1.8, 2.55, 21.3, 22.05 s from its start), which
     the switch times avoid.
"""
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "splice"))
import smoke                                                        # noqa: E402
from hatari_headless import HeadlessSession, sound_capture_arguments   # noqa: E402

# scancodes (include/ste.h, src/setup.c, src/menu.c)
KEY_V, KEY_C, KEY_X = 0x2f, 0x2e, 0x2d          # STE_KEY_BLITTER, STE_KEY_DMA_SOUND, STE_KEY_BOTH
F1, RETURN, BACKSPACE, KEYPAD_1 = 0x3b, 0x1c, 0x0e, 0x6d
BLITTER, DMA_SOUND, BOTH = 1, 2, 3               # STE_BLITTER, STE_DMA_SOUND, STE_ALL
VIDEO = 4                                        # STE_VIDEO: present on an STE (its fine scroll), not switched by keys
# the state logic, from both on: (key, state after)
KEY_STEPS = ((KEY_V, DMA_SOUND), (KEY_V, BOTH), (KEY_C, BLITTER), (KEY_X, BOTH), (KEY_X, 0), (KEY_X, BOTH))
NAME_SLOT_BYTES = 32                             # player_names: a 32-byte name per player, slot 1 the second
OLD_NAME_KEYS = 20                               # Backspaces to clear the name keypad 1 gave the slot
TYPE_SECONDS = 0.12
# a Mega ST: (key, state after), from the blitter on
MEGA_ST_STEPS = ((KEY_C, BLITTER), (KEY_X, 0), (KEY_X, BLITTER))
PALETTE_0 = 0xff8240
PALETTE_BITS = 0x777                             # what an ST's palette register reads back
FLASH_ON, FLASH_OFF = 0x070, 0x700               # src/ste.c
FLASH_GONE_SECONDS = 2.0                         # FLASH_FRAMES (50) are a second
FLASH_LOOK_SECONDS = 0.08                        # the key down, the interrupt's flash shown
SCANCODE_RELEASE = 0x80
DMA_CONTROL = 0xff8901
DMA_PLAYING = 0x03                               # play, loop
SOUND_RATE = 44100
SWITCHES = ((5, KEY_C, 0), (9, KEY_C, DMA_PLAYING), (13, KEY_X, 0), (17, KEY_X, DMA_PLAYING))   # s after the music, key,
RECORD_SECONDS = 20                                                                             # ...the DMA control then
SWITCH_BEFORE, SWITCH_AFTER = 0.2, 1.0           # s around a switch where no silence may fall
SETTLE_SECONDS = 1.0                             # a switch reaches the DMA at the next VBL
SILENCE_WINDOW = 0.05                            # seconds
SILENCE_RMS = 50                                 # of 32767: a window this quiet is a gap


def boot(name, machine, sound_wav=None, real_time=False):
    work = smoke.OUT / name
    drive = smoke.stage_drive(name, smoke.RELEASE_PRG)
    argv = smoke.hatari_command() + ["--harddrive", str(drive)]
    argv[argv.index("--machine") + 1] = machine
    if sound_wav or real_time:
        argv[argv.index("--fast-forward") + 1] = "off"             # a recording, a flash: in real time
    if sound_wav:
        argv[argv.index("--sound") + 1] = str(SOUND_RATE)
        argv += sound_capture_arguments(work / "hatari.cfg", sound_wav)
    session = HeadlessSession(argv, log_path=work / "hatari.log", fifo_path=work / "hatari.fifo", work_dir=work / "work")
    base = smoke.wait_for_load(session, smoke.RELEASE_PRG)
    if base is None:
        session.close()
        raise SystemExit(f"{name}: FULL.PRG never appeared in RAM")
    symbols = smoke.c_symbols("release")
    return session, lambda symbol: smoke.runtime(base, symbols[symbol])


def byte_at(session, address):
    return session.savebin("byte.bin", address, 1)[0]


def to_menu(session, at):
    menu = smoke.arm_marker(session, "menu", at("select_poll"))
    if not smoke.press_until(session, None, [menu], "waiting for the main menu"):
        raise SystemExit("the main menu never came")
    session.wait(smoke.MENU_SETTLE_SECONDS)


def check_plain_st(problems):
    session, at = boot("st", "st")
    try:
        to_menu(session, at)
        for key in (KEY_V, KEY_C, KEY_X):
            session.key(key)
        present, enabled = byte_at(session, at("ste_present")), byte_at(session, at("ste_enabled"))
        print(f"plain ST: present {present}, enabled after V C X {enabled}")
        if present or enabled:
            problems.append("a plain ST found or turned on an STE feature")
    finally:
        session.close()


def check_mega_st(problems):
    session, at = boot("megast", "megast")
    try:
        to_menu(session, at)
        state, present = byte_at(session, at("ste_enabled")), byte_at(session, at("ste_present"))
        print(f"Mega ST: present {present}, enabled {state}")
        if state != BLITTER:
            problems.append(f"a Mega ST started with {state}, not the blitter alone")
        if present & VIDEO:
            problems.append("a Mega ST found the STE's video")
        for key, want in MEGA_ST_STEPS:
            session.key(key)
            got = byte_at(session, at("ste_enabled"))
            print(f"  key {key:#04x}: {got} (want {want})")
            if got != want:
                problems.append(f"Mega ST: key {key:#04x} left {got}, not {want}")
    finally:
        session.close()


def palette_0(session):
    return int.from_bytes(session.savebin("palette.bin", PALETTE_0, 2), "big") & PALETTE_BITS


def check_keys_and_typing(problems):
    session, at = boot("ste_keys", "ste", real_time=True)
    try:
        to_menu(session, at)
        state, present = byte_at(session, at("ste_enabled")), byte_at(session, at("ste_present"))
        print(f"STE: present {present}, enabled {state}")
        if state != BOTH:
            problems.append(f"an STE started with {state}, not both on")
        if present != BOTH | VIDEO:
            problems.append(f"an STE found {present}, not the blitter, the DMA sound and the video")
        before = palette_0(session)
        for number, (key, want) in enumerate(KEY_STEPS):
            if number == 0:                                       # V, the blitter off: colour 0 red while it is down
                session.send(f"hatari-event keydown {key:#04x}")
                session.wait(FLASH_LOOK_SECONDS)
                flashed = palette_0(session)
                session.send(f"hatari-event keyup {key | SCANCODE_RELEASE:#04x}")
            else:
                session.key(key)
            got = byte_at(session, at("ste_enabled"))
            print(f"  key {key:#04x}: {got} (want {want})")
            if got != want:
                problems.append(f"key {key:#04x} left {got}, not {want}")
            if number == 0:                                       # ...then the colour back
                session.wait(FLASH_GONE_SECONDS)
                after = palette_0(session)
                print(f"  colour 0: {before:#05x}, flashed {flashed:#05x}, then {after:#05x}")
                if flashed != FLASH_OFF or after != before:
                    problems.append(f"the flash: {flashed:#05x} then {after:#05x}, not {FLASH_OFF:#05x} then {before:#05x}")
        setup, field = smoke.arm_marker(session, "setup", at("player_setup_screen")), None
        if not smoke.press_until(session, smoke.F2, [setup], "pressing F2 (new game)"):
            problems.append("the set-up screen never came")
            return
        session.wait(smoke.MENU_SETTLE_SECONDS)
        session.key(KEYPAD_1)                                     # an emblem: the slot used, so F1 edits its name
        field = smoke.arm_marker(session, "field", at("text_field_typed"))
        if not smoke.press_until(session, F1, [field], "pressing F1 (the name)"):
            problems.append("the name field never opened")
            return
        for key in (BACKSPACE,) * OLD_NAME_KEYS + (KEY_V, KEY_C, KEY_X):
            session.key(key, TYPE_SECONDS)
            session.wait(TYPE_SECONDS)
        typing_state = byte_at(session, at("ste_enabled"))
        session.key(RETURN)
        session.wait(1)
        name = session.savebin("name.bin", at("player_names") + NAME_SLOT_BYTES, NAME_SLOT_BYTES).split(b"\0")[0]
        print(f"  typed in a name field: {name!r}, enabled {typing_state}")
        if name != b"VCX" or typing_state != BOTH:
            problems.append(f"the name field took the keys: name {name!r}, enabled {typing_state}")
    finally:
        session.close()


def check_switching_music(problems):
    import array
    import statistics
    import wave
    wav = smoke.OUT / "ste_music" / "music.wav"
    session, at = boot("ste_music", "ste", wav)
    try:
        to_menu(session, at)
        music = smoke.arm_marker(session, "music", at("start_music"))
        if not smoke.press_until(session, F1, [music], "pressing F1 (the intro) until its music starts"):
            problems.append("the intro's music never started")
            return

        def switching(seconds):
            started = time.monotonic()
            for when, key, control in SWITCHES:
                while time.monotonic() - started < when:
                    session.wait(SILENCE_WINDOW)
                session.key(key)
                session.wait(SETTLE_SECONDS)
                got = byte_at(session, DMA_CONTROL)
                print(f"  {when} s: key {key:#04x}, the DMA's control {got:#04x} (want {control:#04x})")
                if got != control:
                    problems.append(f"after key {key:#04x} at {when} s the DMA's control is {got:#04x}, not {control:#04x}")
            while time.monotonic() - started < seconds:
                session.wait(SILENCE_WINDOW)

        if byte_at(session, DMA_CONTROL) != DMA_PLAYING:
            session.wait(SETTLE_SECONDS)
        first = byte_at(session, DMA_CONTROL)
        print(f"  the music started: the DMA's control {first:#04x}")
        if first != DMA_PLAYING:
            problems.append(f"the music started without the DMA (control {first:#04x})")
        session.record_sound(RECORD_SECONDS, during=switching)
    finally:
        session.close()
    with wave.open(str(wav)) as recording:
        rate, channels = recording.getframerate(), recording.getnchannels()
        samples = array.array("h", recording.readframes(recording.getnframes()))   # 16-bit, little-endian like the host
    mono = samples[::channels]
    window = int(rate * SILENCE_WINDOW)
    near = [n for when, _, _ in SWITCHES
            for n in range(int((when - SWITCH_BEFORE) / SILENCE_WINDOW), int((when + SWITCH_AFTER) / SILENCE_WINDOW))]
    gaps = [round(n * SILENCE_WINDOW, 2) for n in near if statistics.pstdev(mono[n * window:(n + 1) * window]) < SILENCE_RMS]
    print(f"  the music recorded {RECORD_SECONDS} s through the switches: {len(gaps)} silent windows near them")
    if gaps:
        problems.append(f"the music went silent at {gaps[:5]} s")


def main():
    smoke.OUT = smoke.PROJECT / "out" / "ste_check"
    problems = []
    check_plain_st(problems)
    check_mega_st(problems)
    check_keys_and_typing(problems)
    check_switching_music(problems)
    for problem in problems:
        print("FAILED:", problem)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
