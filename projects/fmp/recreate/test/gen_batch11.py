"""Case generators for batch 11: sprite drawers on draw_sprite, the setup emblems, the unit info view."""
from recreate_kit.batch.cases import case
from gen_batch10 import ENTRIES, SPRITE_MIRRORED
from world import BARGE, LAYER, RECORD, TURRET, ASTRONEF, UNIT_TABLE, UNITS, long, word, world

SCREEN, BANK = 0x80000, 0x90000
SCREEN_BACK = 0x2ab70
DIGIT_SPRITES, CADRE_SPRITES, EMBLEM_CHOICE_SPRITES, EMBLEM_SPRITES = 0x2b122, 0x2b126, 0x2bae4, 0x2ad56
TIMER = 0x2ae26                         # seconds, -, minutes, tens (words at +0, +4, +6)
PENDING_MOVE_COST, BONUS_ACTION_POINTS, ACTION_POINTS_SPENT, ACTION_POINTS = 0x2ae62, 0x2abfc, 0x2abfa, 0x2ac12
SETUP_SLOT_USED = 0x2bad8
PAK = 0x98000                          # two pak containers (long offsets to their entries, pak_entry)


def _bank(rng):
    """ENTRIES sprites of 1-4 groups by 1-16 rows for the indices 0..ENTRIES-1, and a copy of each stored
    mirrored for -1..-ENTRIES: no index disagrees with its sprite's SPRITE_MIRRORED bit, so draw_sprite
    never mirrors in place. (It would rewrite the header, and the attribution pass's poisoned header then
    makes a sprite wide enough to run the mirror buffer over SCREEN_BACK_PTR.)"""
    plain, mirrored = [], []
    for _ in range(ENTRIES):
        groups, rows = rng.randint(1, 4), rng.choice((1, 8, 16, rng.randint(1, 16)))
        data = bytes(rng.choice((0, 0, 0xff, rng.randrange(256))) for _ in range(groups * rows * 8))
        plain.append(bytes((groups, rows)) + data)
        mirrored.append(bytes((groups | SPRITE_MIRRORED, rows)) + data)
    at, offsets, blob = ENTRIES * 4, [], b""
    for sprite in plain + mirrored:
        offsets.append(at + len(blob))
        blob += sprite
    table = b"".join(long(o) for o in offsets[:ENTRIES])
    below = b"".join(long(o) for o in reversed(offsets[ENTRIES:]))          # entry -k at BANK - 4k
    return {BANK - ENTRIES * 4: below, BANK: table + blob}


def _screen_and_bank(rng, shift, bank_ptr):
    bank = _bank(rng)
    return {**bank, SCREEN_BACK + shift: long(SCREEN), bank_ptr + shift: long(BANK),
            SCREEN: bytes(rng.randrange(256) for _ in range(32000))}


def _position(rng):
    return [rng.randrange(-20, 320), rng.randrange(-20, 200)]


@case("draw_number_sprites", count=150, max_insns=2_000_000)
def draw_number_sprites(rng, shift):
    while True:
        yield [rng.choice((rng.randrange(0, ENTRIES * 10), rng.randrange(-15, 0), 0, 9, 10))] + _position(rng), \
            _screen_and_bank(rng, shift, DIGIT_SPRITES)


@case("draw_timer", count=100, max_insns=2_000_000)
def draw_timer(rng, shift):
    while True:
        pokes = _screen_and_bank(rng, shift, DIGIT_SPRITES)
        pokes[TIMER + shift] = b"".join(word(rng.randrange(ENTRIES)) for _ in range(4))
        yield _position(rng), pokes


@case("draw_action_points", count=100, max_insns=2_000_000)
def draw_action_points(rng, shift):
    while True:
        pokes = _screen_and_bank(rng, shift, DIGIT_SPRITES)
        for address in (PENDING_MOVE_COST, BONUS_ACTION_POINTS, ACTION_POINTS_SPENT, ACTION_POINTS):
            pokes[address + shift] = word(rng.randrange(0, 12))
        yield _position(rng), pokes


@case("draw_message_bar", count=100, max_insns=4_000_000)
def draw_message_bar(rng, shift):
    while True:
        yield _position(rng) + [rng.choice((0, 1, 2, 3, 4, rng.randrange(0, 40)))], _screen_and_bank(rng, shift, CADRE_SPRITES)


@case("draw_setup_icons", count=60, max_insns=4_000_000)
def draw_setup_icons(rng, shift):
    while True:
        yield [rng.randrange(0, ENTRIES - 6)], _screen_and_bank(rng, shift, EMBLEM_CHOICE_SPRITES)


@case("draw_chosen_emblems", count=60, max_insns=4_000_000)
def draw_chosen_emblems(rng, shift):
    while True:
        pokes = _screen_and_bank(rng, shift, EMBLEM_SPRITES)
        # the word after the four (whatever follows in the original) non-zero, so a fifth slot would be drawn
        pokes[SETUP_SLOT_USED + shift] = b"".join(word(rng.choice((0, 1, 0x100))) for _ in range(4)) + word(1)
        yield [], pokes


@case("pick_computer_opponent", count=60)
def pick_computer_opponent(rng, shift):
    while True:
        sprite = bytes((1, 4)) + bytes(rng.randrange(256) for _ in range(1 * 4 * 8 + 4))   # 1 group x 4 rows
        emblems = PAK
        slots = PAK + 0x1000
        pokes = {emblems: long(8) + long(8) + sprite, slots: long(8) + long(8 + 64) + bytes(64) + bytes(64),
                 EMBLEM_CHOICE_SPRITES + shift: long(emblems), EMBLEM_SPRITES + shift: long(slots)}
        yield [rng.randrange(2), rng.randrange(2)], pokes


@case("show_unit_info", count=200)
def show_unit_info(rng, shift):
    while True:
        state, pokes = world(rng, shift)
        kinds = [state.units(unit_type=t) for t in (BARGE, LAYER, TURRET, ASTRONEF)]
        pick = rng.choice([k for k in kinds if k] + [list(range(1, UNITS))])
        yield [rng.randrange(-30, 200), rng.randrange(-30, 150), UNIT_TABLE + rng.choice(pick) * RECORD], pokes
