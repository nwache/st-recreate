"""Case generators for batch 111: ikbd_read_byte, the IKBD driver's byte reader, and acia_interrupt, the ACIA
interrupt that calls it until the MFP's GPIP shows the line idle.

The ACIA's status and data bytes are declared through the seeded hardware model. Its data port is VOLATILE (each read
pops a byte), so a case may read it once: the original reads it again at the end when bit 5 (overrun) is set in d2's
low byte, and d2 is not always the status by then -- a key of KEY_BIT_TABLE leaves its table word there, a joystick
packet IKBD_MODE, an unknown key 0. So the overrun bit is set only where the run reads the port once: when no byte was
received (bit 0 clear), or when d2 has been replaced by a byte without bit 5 (that pins the replacement): a table
key's bit when it is pressed, 0 for another key, the mode. A table key's RELEASE leaves the bit's complement in d2,
which always has bit 5 (no table bit is $20), so the original reads the port again whatever the status: no case releases one
(STATUS.md, batch 111: unpinned).

The MIDI ACIA's ports ($FFFC04/06, read when the IKBD ACIA's status has no IRQ bit) are not in the kit's model: every
status has bit 7 set. GPIP is static, so acia_interrupt's cases have bit 4 high (the line idle after one byte); with it
low the original would loop for ever.

Packets use the game's own tables (handlers at $2A15E, lengths at $2A1BA): a header opens one, a byte inside it is
stored, the last byte dispatches it. The index runs past the length now and then (the unsigned compare completes it).
"""
from recreate_kit.batch.cases import HW_SEED, case
from world import long, word

ACIA_STATUS, ACIA_DATA, MFP_GPIP = 0xfffc00, 0xfffc02, 0xfffa01
ACIA_RX_FULL, ACIA_OVERRUN, ACIA_IRQ, GPIP_ACIA_IRQ = 0x01, 0x20, 0x80, 0x10

IKBD_MODE, PACKET_LEN, PACKET_INDEX, KEYBOARD_REMAP = 0x2a192, 0x2a194, 0x2a196, 0x2a18e
ARROW_KEY_BITS, JOYSTICK0, JOYSTICK1, PACKET, LAST_KEY = 0x2a19a, 0x2a19e, 0x2a1a4, 0x2a1b0, 0x2a198
MOUSE_X, MOUSE_CLAMPED, MOUSE_BOX = 0x2a1ac, 0x2a1a8, 0x2a254   # the box: min x, min y, max x, max y
FIRST_HEADER = 0xf6
PACKET_LENGTHS = (8, 6, 3, 3, 3, 3, 7, 3, 2, 2)                    # the game's table at $2A1BA, header $f6 on
TABLE_KEYS = (0x39, 0x48, 0x50, 0x4b, 0x4d)                       # KEY_BIT_TABLE's keys: space, the arrows
# the game's tables, as FULL.PRG holds them: the key words KEY_BIT_TABLE ($2A18A) points at, the handlers per header
# (joystick 0 / 1, mouse, ignore: relocated pointers), and the remap table (a QWERTY -> AZERTY swap of five keys)
KEY_BIT_TABLE, KEY_WORDS = 0x2a18a, 0x2a1c4
KEY_WORDS_DATA = bytes.fromhex("8039 0148 0250 044b 084d 0000")
HANDLERS, LENGTHS, REMAP = 0x2a15e, 0x2a1ba, 0x2a1d0
JOYSTICK0_PACKET, JOYSTICK1_PACKET, IGNORE_PACKET, MOUSE_PACKET = 0x269c0, 0x269c8, 0x269f0, 0x269f2
HANDLER_TABLE = (IGNORE_PACKET, IGNORE_PACKET) + (MOUSE_PACKET,) * 4 + (IGNORE_PACKET, IGNORE_PACKET,
                                                                       JOYSTICK0_PACKET, JOYSTICK1_PACKET)
REMAP_SWAPS = {0x10: 0x1e, 0x1e: 0x10, 0x11: 0x2c, 0x2c: 0x11, 0x27: 0x33, 0x33: 0x27}
# IKBD_MODE values without bit 5 (a joystick packet leaves the mode in d2): mouse, 2, mouse + fire, and two others
MODES = (0, 2, 3, 1, 0x103)


def _tables(shift):
    """{address: bytes} for the game's own tables the reader goes through."""
    return {KEY_BIT_TABLE + shift: long(KEY_WORDS + shift), KEY_WORDS + shift: KEY_WORDS_DATA,
            HANDLERS + shift: b"".join(long(handler + shift) for handler in HANDLER_TABLE),
            LENGTHS + shift: bytes(PACKET_LENGTHS), REMAP + shift: bytes(REMAP_SWAPS.get(n, n) for n in range(0x80))}


def _scancode(rng):
    """A byte below the packet headers: a table key pressed, or another key pressed or released -- now and then one
    the remap swaps, or scancode 0 (the table's end marker matches it: the original stops before comparing)."""
    if rng.random() < 0.4:
        return rng.choice(TABLE_KEYS)
    if rng.random() < 0.3:                                          # a swapped key, or key 0, pressed or released
        key = rng.choice(tuple(REMAP_SWAPS)) if rng.random() < 0.7 else 0
        return key | rng.choice((0, 0x80))
    while True:
        code = rng.randrange(FIRST_HEADER)
        if code & 0x7f not in TABLE_KEYS:
            return code


def _packet(rng, shift):
    """(incoming byte, pokes, d2 replaced?) for a byte that lands in an open packet."""
    kind = rng.randrange(len(PACKET_LENGTHS))
    length = PACKET_LENGTHS[kind]
    index = rng.choice((length, length, rng.randrange(2, length + 1), length + rng.randrange(1, 4)))
    body = bytes((kind * 4, FIRST_HEADER + kind)) + bytes(rng.randrange(256) for _ in range(8))
    pokes = {PACKET + shift: body, PACKET_LEN + shift: word(length), PACKET_INDEX + shift: word(index)}
    joystick = index >= length and kind >= 8                        # $fe / $ff complete: d2 = IKBD_MODE
    return rng.randrange(256), pokes, joystick


def _scene(rng, shift):
    """The driver's state: a status byte and what the case reads, the packet / key state, the pointer."""
    mode = rng.choice(MODES)
    pokes = {IKBD_MODE + shift: word(mode), KEYBOARD_REMAP + shift: word(rng.choice((0, 0, 1, 0x100))),
             ARROW_KEY_BITS + shift: bytes((rng.randrange(256),)),
             JOYSTICK0 + shift: word(rng.randrange(0x10000)), JOYSTICK1 + shift: word(rng.randrange(0x10000)),
             MOUSE_X + shift: word(rng.randrange(-40, 360)) + word(rng.randrange(-40, 240)),
             MOUSE_CLAMPED + shift: bytes((rng.choice((0, 0xff)),)),
             MOUSE_BOX + shift: word(rng.randrange(0, 20)) + word(rng.randrange(0, 20))
             + word(rng.randrange(300, 320)) + word(rng.randrange(180, 200)),
             PACKET_INDEX + shift: word(0), LAST_KEY + shift: bytes((rng.randrange(1, 256),)), **_tables(shift)}
    status = ACIA_IRQ | (rng.randrange(256) & 0x5e)                # bits 1-4 and 6 random, overrun decided below
    seed = {}
    shape = rng.choice(("idle", "key", "key", "header", "packet", "packet", "packet"))
    replaced = False                                                # d2 holds a byte without bit 5 at the end
    if shape == "idle":
        replaced = True                                             # nothing read yet: one read at the end is fine
        seed[ACIA_DATA] = rng.randrange(256)
    else:
        status |= ACIA_RX_FULL
        if shape == "key":
            byte = _scancode(rng)
            replaced = True                                         # the key's bit, or 0: never bit 5
        elif shape == "header":
            byte = rng.randrange(FIRST_HEADER, 0x100)
        else:
            byte, packet, replaced = _packet(rng, shift)
            pokes.update(packet)
        seed[ACIA_DATA] = byte
    if replaced and rng.random() < 0.5:
        status |= ACIA_OVERRUN
    seed[ACIA_STATUS] = status
    pokes[HW_SEED] = seed
    return pokes


# poison=False (both): the reader rewrites the packet index it reads first, and the flipped index sends a byte into a
# packet that is not open, whose flipped handler offset the original jumps through
@case("ikbd_read_byte", count=400, poison=False)
def ikbd_read_byte(rng, shift):
    while True:
        yield [], _scene(rng, shift)


@case("acia_interrupt", count=60, poison=False)
def acia_interrupt(rng, shift):
    while True:
        pokes = _scene(rng, shift)
        pokes[HW_SEED][MFP_GPIP] = rng.randrange(256) | GPIP_ACIA_IRQ
        yield [], pokes
