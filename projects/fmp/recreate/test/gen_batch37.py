"""Case generators for batch 37: the input waits, driven by the kit's scheduled-write model.

The IKBD interrupt writes MOUSE_BUTTONS and LAST_KEY while these spin, so each case carries a schedule
(cases.SCHEDULE): a store at the wait's re-read instruction just before its Nth arrival there, after a few idle
polls now and then. A run may schedule at most 8 stores (os.h's OS_SCHED_MAX).
"""
from recreate_kit.batch.cases import SCHEDULE, WAIT_SITES, case
from gen_batch23 import _scene

MOUSE_BUTTONS, LAST_KEY = 0x2a19c, 0x2a198
SELECT_POLL_PC = 0x194ea                     # poll_select_input's first read: wait_for_press's clock
KEY_DOWN_WAIT_PC, ESC_UP_WAIT_PC, KEY_UP_WAIT_PC = 0x1eb22, 0x1eb32, 0x1ec1a
SCANCODE_RETURN, SCANCODE_ENTER, SCANCODE_ESC, SCANCODE_BACKSPACE, SCANCODE_TAB = 0x1c, 0x72, 0x01, 0x0e, 0x0f
SCHED_MAX = 8
BUFFER = 0x54000


class Schedule:
    """stores keyed to wait sites, each `idle` polls after the previous arrival there"""

    def __init__(self):
        self.entries, self.arrivals = [], {}

    def store(self, pc, addr, value, idle=0):
        self.arrivals[pc] = self.arrivals.get(pc, 0) + idle + 1
        self.entries.append({"pc": pc, "nth": self.arrivals[pc], "addr": addr, "width": 1, "value": value})

    def pokes(self, sites, shift=0):
        """the entries and sites, each wait PC moved by `shift` (the splice test loads the program higher)"""
        return {SCHEDULE: [{**e, "pc": e["pc"] + shift} for e in self.entries], WAIT_SITES: [pc + shift for pc in sites]}


def _idle(rng):
    return rng.choice((0, 0, 1, 3))


@case("wait_for_press", count=40, poison=False, max_insns=2_000_000)
def wait_for_press(rng, shift):
    """down at the start (a button, Return, Enter or Tab) or not; released, then pressed"""
    while True:
        schedule, pokes = Schedule(), {}
        held = rng.random() < 0.6
        address = rng.choice((MOUSE_BUTTONS, LAST_KEY))
        down = rng.randrange(1, 4) if address == MOUSE_BUTTONS else rng.choice((SCANCODE_RETURN, SCANCODE_ENTER, SCANCODE_TAB))
        pokes[MOUSE_BUTTONS + shift] = bytes([down if held and address == MOUSE_BUTTONS else 0])
        pokes[LAST_KEY + shift] = bytes([down if held and address == LAST_KEY else rng.choice((0, 0, 0x39))])
        if held:
            schedule.store(SELECT_POLL_PC, address + shift, 0, _idle(rng))
        else:
            schedule.arrivals[SELECT_POLL_PC] = 1        # the release wait's one poll sees nothing down
        schedule.store(SELECT_POLL_PC, address + shift, down, _idle(rng))
        pokes.update(schedule.pokes([SELECT_POLL_PC], shift))
        yield [], pokes


FIELD_KEYS = [code for code in range(0x02, 0x0c)] + [code for code in range(0x10, 0x1a)] + [0x1e, 0x20, 0x24, 0x2c, 0x31, 0x39]
OTHER_KEYS = (0x0c, 0x0d, 0x3b, 0x4b)        # none, '-', F1, a cursor key: no change


@case("input_text_field", count=80, poison=False, max_insns=20_000_000)
def input_text_field(rng, shift):
    """keys typed (at most three before the last: a key and its release take two stores), then Return, Enter
    or Esc; letters, digits and space, Backspace, keys that change nothing, more keys than the field holds"""
    while True:
        _, pokes = _scene(rng, shift)
        schedule = Schedule()
        max_len = rng.choice((1, 2, 3, rng.randrange(1, 13)))
        keys = [rng.choice((rng.choice(FIELD_KEYS), rng.choice(FIELD_KEYS), SCANCODE_BACKSPACE, rng.choice(OTHER_KEYS)))
                for _ in range(rng.randrange(0, 4))]
        last = rng.choice((SCANCODE_RETURN, SCANCODE_RETURN, SCANCODE_ENTER, SCANCODE_ESC))
        pokes[MOUSE_BUTTONS + shift] = b"\0"
        first_held = keys and rng.random() < 0.2      # the first key already down: its wait's first poll sees it
        pokes[LAST_KEY + shift] = bytes([keys[0] if first_held else 0])
        for n, key in enumerate(keys):
            if n or not first_held:
                schedule.store(KEY_DOWN_WAIT_PC, LAST_KEY + shift, key, _idle(rng))
            else:
                schedule.arrivals[KEY_DOWN_WAIT_PC] = 1
            schedule.store(KEY_UP_WAIT_PC, LAST_KEY + shift, 0, _idle(rng))
        schedule.store(KEY_DOWN_WAIT_PC, LAST_KEY + shift, last, _idle(rng))
        if last == SCANCODE_ESC:
            schedule.store(ESC_UP_WAIT_PC, LAST_KEY + shift, 0, _idle(rng))
        assert len(schedule.entries) <= SCHED_MAX
        pokes.update(schedule.pokes([KEY_DOWN_WAIT_PC, ESC_UP_WAIT_PC, KEY_UP_WAIT_PC], shift))
        pokes[BUFFER] = bytes(rng.randrange(256) for _ in range(16))
        yield [BUFFER, rng.randrange(0, 30), rng.randrange(0, 190), max_len], pokes
