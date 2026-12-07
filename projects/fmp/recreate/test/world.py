"""A random but CONSISTENT Full Metal Planète game state, as harness pokes.

Most game-logic functions read the same few structures through pointer globals: the unit table, the
board maps, the player arrays. `world(rng, shift)` builds all of them in scratch memory and points the
globals at them, so a case generator writes a few lines instead of a world of its own. "Consistent"
means the invariants the game keeps: a unit on the board stands on its hex in unit_map (both hexes for
a barge); a carried unit is off the map, flagged 4, its transporter in +0xa and itself in the
transporter's cargo; each player owns one astronef (type 9) and three turrets (type 4) in
player_turrets; ore items (>= 0xf0) lie on free hexes.

`shift` moves every address INSIDE the program (the globals) and nothing in scratch: atari/splice/
test_splice.py loads the programs away from the Ghidra base, so a missed relocation shows.

The layout below is the game's own (names.txt): unit record +0 owner, +1 owner slot, +2 type, +3 shots,
+4 flags, +5 facing, +6/+7 column/row, +8/+9 second hex, +0xa transporter word, +0xc.. cargo.
"""
import struct

BOARD_COLS, BOARD_ROWS = 37, 24
HEXES = BOARD_COLS * BOARD_ROWS
UNITS = 85                           # records 0..84; 0 is scratch, 1..84 are units
RECORD = 16
ASTRONEF_UNITS = range(0x51, 0x55)   # player p's astronef is unit 0x50 + p
ORE_FIRST = 0xf0

# unit record fields
OWNER, SLOT, TYPE, SHOTS, FLAGS, FACING, COL, ROW, COL2, ROW2, TRANSPORTER, CARGO = 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12
CARGO_SLOTS = 4
TANK, SUPER_TANK, BOAT, TURRET, CRAB, BARGE, LAYER, PONTOON, ASTRONEF = range(1, 10)
STUCK, FREE, CARRIED, DESTROYED, REBUILDABLE = 1, 2, 4, 0x10, 0x20

# scratch (absolute; clear of the program, the Malloc arena at 0x4c000 and ai_script_inputs.py's areas)
UNIT_TABLE = 0x70000
UNIT_MAP = 0x70800
PONTOON_MAP = 0x70c00
ZONE_MAP = 0x71000
LANDING_ZONE_MAP = 0x71400
HEX_FLAGS = 0x71800
HEX_FLAGS_SCRATCH = 0x72000
MAP_NORMAL, MAP_LOW, MAP_HIGH = 0x72800, 0x72c00, 0x73000
UNIT_LISTS = 0x73400                 # player p's 73-byte list at UNIT_LISTS + p * 0x50
UNIT_LIST_STRIDE, UNIT_LIST_LEN = 0x50, 0x49
AI_COMMANDS = 0x73800                # player p's command list at AI_COMMANDS + p * 0x100
AI_COMMANDS_STRIDE = 0x100
AI_HEX_SCORES = 0x74000              # player p's 888-byte map at AI_HEX_SCORES + p * 0x400
AI_HEX_SCORES_STRIDE = 0x400

# program globals (Ghidra addresses, names.txt)
G = dict(ai_hex_scores=0x2ac76, unit_table=0x2a940, unit_first=0x2a944, unit_map=0x2ac16, hex_flags=0x2ac1a, pontoon_map=0x2ac1e,
         zone_overlay_map=0x2ac22, landing_zone_map=0x2b19c, hex_flags_scratch=0x2ad52, map_normal=0x2ab5c,
         map_current=0x2ab60, map_low=0x2ab64, map_high=0x2ab68, player_unit_lists=0x2aa90, ai_commands=0x2ac8a,
         current_player=0x2ab74, num_players=0x2abd4, turn_number=0x2abd8, action_points=0x2ac12, tide=0x2ab5a,
         player_active=0x2ab80, player_is_computer=0x2ab8c, player_astronef=0x2abb4, player_turrets=0x2ab96,
         alliance_matrix=0x2ac26, other_players_bits=0x2ae04, player_bit=0x2ae0e, player_astronefs_owned=0x2abfe,
         saved_action_points=0x2ac08, action_points_spent=0x2abfa, selected_unit=0x2ae50, view_col=0x2ab6e,
         view_row=0x2ab6c, game_over=0x2ac14, player_landing_site=0x2abc8, ore_aboard=0x2aefa,
         player_units_aboard=0x2ac9e, player_ore_aboard=0x2aca8)
PLAYERS = range(1, 5)
TURRETS_PER_PLAYER = 3


def word(value):
    return struct.pack(">H", value & 0xffff)


def long(value):
    return struct.pack(">I", value & 0xffffffff)


def hex_index(col, row):
    return col * BOARD_ROWS + row


class World:
    """The state, kept as Python data so a generator can ask about it (which units are where)."""

    def __init__(self, rng, shift=0):
        self.rng, self.shift = rng, shift
        self.records = [bytearray(RECORD) for _ in range(UNITS)]
        self.unit_map = bytearray(HEXES)
        self.pontoon_map = bytearray(HEXES)
        self.num_players = rng.randint(2, 4)
        self.current_player = rng.randint(1, self.num_players)
        self._populate()

    def g(self, name):
        """A program global's address in this run."""
        return G[name] + self.shift

    def _free_hex(self):
        while True:
            hx = self.rng.randrange(HEXES)
            if not self.unit_map[hx]:
                return hx

    def _place(self, unit, hx):
        record = self.records[unit]
        record[COL], record[ROW] = divmod(hx, BOARD_ROWS)
        self.unit_map[hx] = unit

    def _populate(self):
        rng = self.rng
        self.astronef = {p: 0x50 + p for p in PLAYERS}
        self.turrets = {}
        next_unit = 1
        for p in PLAYERS:                                            # astronef + three turrets
            astronef = self.astronef[p]
            rec = self.records[astronef]
            rec[OWNER] = p if p <= self.num_players else 0
            rec[SLOT], rec[TYPE], rec[FLAGS], rec[FACING] = p, ASTRONEF, FREE, rng.randrange(6)
            self._place(astronef, self._free_hex())
            self.turrets[p] = []
            for _ in range(TURRETS_PER_PLAYER):
                turret = next_unit
                next_unit += 1
                trec = self.records[turret]
                trec[OWNER] = rec[OWNER]
                trec[SLOT], trec[TYPE], trec[FACING] = p, TURRET, rng.randrange(6)
                trec[FLAGS] = rng.choice((FREE, FREE, DESTROYED, REBUILDABLE | DESTROYED))
                self._place(turret, self._free_hex())
                self.turrets[p].append(turret)
        transporters = []
        for unit in range(next_unit, 0x51):
            rec = self.records[unit]
            owner = rng.choice([0] + list(range(1, self.num_players + 1)) * 3)
            rec[OWNER], rec[SLOT] = owner, owner
            rec[TYPE] = rng.choice((TANK, TANK, SUPER_TANK, BOAT, CRAB, BARGE, LAYER, PONTOON))
            rec[SHOTS] = rng.randrange(3)
            rec[FACING] = rng.randrange(6)
            rec[FLAGS] = rng.choice((FREE, FREE, FREE, STUCK, DESTROYED | FREE))
            if owner == 0 and rng.random() < 0.5:
                continue                                             # in the reserve: off the board
            barges = [t for t in transporters if self.records[t][TYPE] == BARGE]
            if rec[TYPE] == CRAB and barges and rng.random() < 0.25:     # a barge carries a crab
                carriers = barges
            elif rec[TYPE] in (TANK, SUPER_TANK, PONTOON) and rng.random() < 0.25:
                carriers = transporters
            else:
                carriers = []
            if carriers:
                carrier = rng.choice(carriers)
                cargo = self.records[carrier]
                for slot in range(CARGO_SLOTS):
                    if not cargo[CARGO + slot]:
                        cargo[CARGO + slot] = unit
                        rec[FLAGS] = CARRIED | FREE
                        struct.pack_into(">H", rec, TRANSPORTER, carrier)
                        break
                if rec[FLAGS] & CARRIED:
                    continue
            hx = self._free_hex()
            self._place(unit, hx)
            if rec[TYPE] == BARGE:                                   # the second hex, next to the first
                col, row = divmod(hx, BOARD_ROWS)
                second = hex_index(col, min(row + 1, BOARD_ROWS - 1))
                if second != hx and not self.unit_map[second]:
                    self.unit_map[second] = unit
                    rec[COL2], rec[ROW2] = divmod(second, BOARD_ROWS)
                else:
                    rec[COL2], rec[ROW2] = rec[COL], rec[ROW]
            if rec[TYPE] in (CRAB, BARGE, LAYER):
                transporters.append(unit)
        for carrier in transporters:                                # ore in a hold, beside or instead of units
            if rng.random() < 0.35:
                cargo = self.records[carrier]
                for slot in range(rng.randrange(1, CARGO_SLOTS + 1)):
                    if not cargo[CARGO + slot]:
                        cargo[CARGO + slot] = rng.randrange(ORE_FIRST, 0x100)
        for _ in range(rng.randint(5, 30)):                         # ore on free hexes
            self.unit_map[self._free_hex()] = rng.randrange(ORE_FIRST, 0x100)
        for _ in range(rng.randint(0, 10)):
            self.pontoon_map[rng.randrange(HEXES)] = rng.choice((0, rng.randrange(1, 0x51), ORE_FIRST))

        if rng.random() < 0.2:                                      # the table's edges: unit 1 and unit 84 as
            for unit in (1, UNITS - 1):                              # anything, so a walk one record short shows
                rec = self.records[unit]
                rec[OWNER] = rng.choice((0, 1, 2, self.current_player))
                rec[TYPE] = rng.randrange(1, 10)
                rec[FLAGS] = rng.choice((FREE, STUCK, FREE | CARRIED))
        self.past_table = bytes(rng.randrange(256) if rng.random() < 0.2 else 0 for _ in range(RECORD))
        if rng.random() < 0.2:                                      # ...or what looks like one more unit
            record = bytearray(RECORD)
            record[OWNER] = record[SLOT] = rng.randint(1, self.num_players)
            record[TYPE], record[FLAGS] = rng.randint(TANK, PONTOON), FREE
            self.past_table = bytes(record)

    def units(self, owner=None, unit_type=None):
        return [u for u in range(1, UNITS) if (owner is None or self.records[u][OWNER] == owner)
                and (unit_type is None or self.records[u][TYPE] == unit_type)]

    def pokes(self):
        rng, out = self.rng, {}
        out[UNIT_TABLE] = b"".join(bytes(r) for r in self.records) + self.past_table   # a walk one record long reads it
        out[UNIT_MAP] = bytes(self.unit_map)
        out[PONTOON_MAP] = bytes(self.pontoon_map)
        out[ZONE_MAP] = bytes(rng.randrange(4) for _ in range(HEXES))
        out[LANDING_ZONE_MAP] = bytes(rng.randrange(16) for _ in range(HEXES))
        flags = b"".join(word(rng.choice((rng.randrange(0x10000) & rng.choice((0xfff0, 0x00ff, 0xffff)), 0x4000,
                                          rng.randrange(0x10000)))) for _ in range(HEXES))
        out[HEX_FLAGS] = flags
        out[HEX_FLAGS_SCRATCH] = flags
        for base in (MAP_NORMAL, MAP_LOW, MAP_HIGH):
            out[base] = bytes(rng.randrange(0x30) for _ in range(HEXES))
        for p in PLAYERS:
            members = [u for u in self.units(owner=p)][:UNIT_LIST_LEN]
            out[UNIT_LISTS + p * UNIT_LIST_STRIDE] = bytes(members) + bytes(UNIT_LIST_LEN - len(members))
            out[AI_COMMANDS + p * AI_COMMANDS_STRIDE] = b"\0"
        pointers = dict(unit_table=UNIT_TABLE, unit_first=UNIT_TABLE + RECORD, unit_map=UNIT_MAP, hex_flags=HEX_FLAGS,
                        pontoon_map=PONTOON_MAP, zone_overlay_map=ZONE_MAP, landing_zone_map=LANDING_ZONE_MAP,
                        hex_flags_scratch=HEX_FLAGS_SCRATCH, map_normal=MAP_NORMAL, map_low=MAP_LOW, map_high=MAP_HIGH,
                        map_current=rng.choice((MAP_NORMAL, MAP_LOW, MAP_HIGH)))
        for name, value in pointers.items():
            out[self.g(name)] = long(value)
        out[self.g("player_unit_lists")] = long(0) + b"".join(long(UNIT_LISTS + p * UNIT_LIST_STRIDE) for p in PLAYERS)
        out[self.g("ai_commands")] = long(0) + b"".join(long(AI_COMMANDS + p * AI_COMMANDS_STRIDE) for p in PLAYERS)
        out[self.g("ai_hex_scores")] = long(0) + b"".join(long(AI_HEX_SCORES + p * AI_HEX_SCORES_STRIDE) for p in PLAYERS)
        for p in PLAYERS:
            out[AI_HEX_SCORES + p * AI_HEX_SCORES_STRIDE] = bytes(rng.choice((0, 0, 1, 2, 3)) for _ in range(HEXES))
        active = [0] + [1 if p <= self.num_players and rng.random() < 0.9 else 0 for p in PLAYERS]
        out[self.g("player_active")] = b"".join(word(v) for v in active)
        out[self.g("player_is_computer")] = b"".join(word(rng.randrange(2)) for _ in range(5))
        out[self.g("player_astronef")] = word(0) + b"".join(word(self.astronef[p]) for p in PLAYERS)
        out[self.g("player_turrets")] = bytes(6) + b"".join(word(t) for p in PLAYERS for t in self.turrets[p])
        out[self.g("alliance_matrix")] = b"".join(word(rng.random() < 0.2) for _ in range(5 * 8))
        bits = [0] + [0x10 << (p - 1) for p in PLAYERS]
        out[self.g("player_bit")] = b"".join(word(b) for b in bits)
        out[self.g("other_players_bits")] = word(0) + b"".join(word(0xf0 & ~bits[p]) for p in PLAYERS)
        out[self.g("player_astronefs_owned")] = b"".join(word(rng.randint(0, 2)) for _ in range(5))
        out[self.g("saved_action_points")] = b"".join(word(rng.choice((0, 5, 10))) for _ in range(5))
        out[self.g("player_landing_site")] = b"".join(word(rng.randrange(15)) for _ in range(5))
        scalars = dict(current_player=self.current_player, num_players=self.num_players,
                       turn_number=rng.randint(1, 25), action_points=rng.randint(0, 25), tide=rng.randrange(3),
                       action_points_spent=rng.randint(0, 5), selected_unit=rng.randrange(0x55),
                       view_col=rng.randrange(30), view_row=rng.randrange(15), game_over=0)   # past both clamps
        for name, value in scalars.items():
            out[self.g(name)] = word(value)
        return out


def ore_number_record(state):
    """{address: bytes} for the "record" an ore item number (ORE_FIRST) would index: a ready shooter of the
    current player. The table ends long before it, so the original never reads it -- unless a guard on the
    unit number is off by one, which these bytes then show."""
    record = bytearray(RECORD)
    record[OWNER], record[TYPE], record[SHOTS], record[FLAGS] = state.current_player, TANK, 3, FREE
    return {UNIT_TABLE + ORE_FIRST * RECORD: bytes(record)}


def world(rng, shift=0):
    """(World, pokes) for one random game state."""
    state = World(rng, shift)
    return state, state.pokes()
