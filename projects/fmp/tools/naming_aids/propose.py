"""Propose `local` names for Ghidra's generic locals from recurring code patterns.

    python3 propose.py decomp.c modules.txt names.txt MODULE [--review]

Prints `local` lines for the module's functions; with --review, also lists each still-generic
local with the lines that use it, for naming by hand.
"""
import re
import sys
from bisect import bisect_right

sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parents[4] / 'tools'))
import split_decomp as sd

GENERIC = re.compile(r'^(?:temp_[0-9a-f]+|[a-z]{1,3}Var\d+|local_[0-9a-f]+|a[su]Stack_[0-9a-f]+|param_\d+)$')
DECL = re.compile(r'^\s+[\w ]+?\s\**(\w+)( \[\d+\])?;$')

# result of a named call -> local name
CALL_NAMES = {
    'hex_step_on_board': 'on_board', 'random16': 'rnd', 'xbios_random': 'rnd', 'strlen': 'len',
    'str_length': 'len', 'gemdos_fopen': 'handle', 'gemdos_fcreate': 'handle', 'gemdos_malloc': 'block',
    'count_turrets_left': 'turrets', 'terrain_class': 'terrain', 'poll_select_input': 'input',
    'find_rect_at': 'button', 'hex_distance': 'dist', 'load_pak_resource': 'pak_block',
    'hex_flags_clear': 'hex_clear', 'count_unit_list': 'list_count', 'unit_at_screen': 'hit',
    'hex_screen_x': 'screen_x', 'hex_screen_y': 'screen_y', 'first_free_cargo_slot': 'free_slot',
    'hexes_adjacent': 'adjacent', 'hex_direction_to': 'dir_to', 'find_capturable_astronef': 'astronef',
    'ready_shooter': 'shooter', 'can_fire_at': 'can_fire', 'fire_range': 'range', 'in_shot_range': 'in_range',
    'transporter_full': 'full', 'unit_carries_ore': 'has_ore', 'count_weather_layers': 'layers',
    'get_pixel': 'pixel', 'get_emblem_pixel': 'pixel', 'handle_hotkeys': 'hotkey_used', 'pak_entry': 'entry',
    'load_file': 'file_data', 'cargo_slot_of': 'slot', 'find_unit_of_type': 'unit_no',
    'min_cost_hex': 'cost', 'unit_move_cost': 'move_cost', 'count_ore_aboard': 'ore', 'file_size': 'size',
    'game_disk_present': 'disk_ok', 'landing_site_taken': 'taken', 'hex_in_list': 'listed',
    'find_ai_command': 'cmd', 'append_ai_command': 'cmd', 'list_ore_hexes': 'ore_count',
    'collect_neighbour_hexes': 'list_end', 'check_mountain_tanks': 'penalised', 'hex_touches_water': 'wet',
    'score_count_units': 'units', 'score_count_ore': 'ore', 'gemdos_fread': 'got', 'gemdos_fwrite': 'put',
    'edge_scroll': 'scrolled', 'set_mouse_cursor_shape': 'old_shape', 'file_selector': 'chosen',
    'input_text_field': 'entered', 'compute_move_range': 'reach', 'hex_on_board': 'on_board',
}


def module_of(mods, addr):
    k = bisect_right([m[0] for m in mods], addr) - 1
    return mods[k][1] if k >= 0 else 'unassigned'


def propose(name, text, taken_globals):
    lines = text.splitlines()
    body = '\n'.join(lines)
    names = []
    for l in lines:
        m = DECL.match(l)
        if m:
            names.append(m.group(1))
    sig = sd.signature(text) or ''
    names += re.findall(r'\b(param_\d+)\b', sig)
    code = re.sub(r'/\*.*?\*/', ' ', body, flags=re.S)
    existing = set(re.findall(r'\b\w+\b', code))
    out = {}
    used = set(n for n in names if not GENERIC.match(n)) | taken_globals

    def give(v, n):
        if v in out or not GENERIC.match(v):
            return
        base, k = n, 2
        while n in used or n in existing - {v}:
            n = f'{base}{k}'
            k += 1
        out[v] = n
        used.add(n)

    for v in names:
        if not GENERIC.match(v) or v.startswith('param_'):
            continue
        e = re.escape(v)
        # for-loop bounds
        m = re.search(rf'for \({e} = (-?\w+); (?:\(short\))?{e} (<=?) ([^;]+);', body) or \
            re.search(rf'{e} = (-?\w+);\s*\n\s*do \{{', body)
        loop_hi = None
        if m and m.lastindex and m.lastindex >= 3:
            loop_hi = m.group(3).strip()
        if re.search(rf'{e} <= _num_players|{e} < _num_players', body):
            give(v, 'player'); continue
        if re.search(rf'\(&player_\w+ \+ {e} \* [24]\)|{e} \* 2 \+ 0x2a[bc]|{e} \* 0x18 \+ 0x2ad8', body) and \
                re.search(rf'{e} < 5', body):
            give(v, 'player'); continue
        if re.search(rf'hex_step(?:_on_board)?\([^;]*\b{e}\b,[^;]*\)', body) and \
                re.search(rf'hex_step\(\w+,\w+,{e}\)|hex_step_on_board\([^,]+,[^,]+,{e}\)|hex_step\([^,]+,[^,]+,{e}\)', body):
            give(v, 'dir'); continue
        if re.search(rf'hex_step\(&{e},|screen_to_hex\([^,;]+,(?:\(short\))?&?{e},|unit_at_screen\([^;]*(?:\(short\))?&{e},', body):
            give(v, 'col'); continue
        if re.search(rf'hex_step\(&\w+,&{e},|screen_to_hex\([^;]*(?:\(short\))?&?\w+,(?:\(short\))?&{e}[,)]|unit_at_screen\([^;]*(?:\(short\))?&?\w+,(?:\(short\))?&{e}[,)]', body):
            give(v, 'row'); continue
        if re.search(rf'{e} < 0x25\b', body) and re.search(rf'{e} \* 0x(18|30)', body):
            give(v, 'col'); continue
        if re.search(rf'{e} < 0x18\b', body):
            give(v, 'row'); continue
        if re.search(rf'{e} < 0x55\b', body):
            give(v, 'unit_no'); continue
        if re.search(rf'{e} = _unit_first;|{e} = \(\w+ \*\)_unit_first;', body):
            give(v, 'unit'); continue
        if re.search(rf'{e} = (?:\(\w+ \*\))?\(?_unit_table \+ [^;]*\* 0x10\)?;', body):
            give(v, 'unit'); continue
        if re.search(rf'{e} \+ 0xc\)|{e} \+ \(short\)\(\w+ \+ 1\) \+ 0xc', body) and re.search(rf'{e} < [24]\b', body):
            give(v, 'slot'); continue
        if re.search(rf'\+ {e} \+ 0xc\)|\+ \(int\){e} \+ 0xc\)', body) and re.search(rf'{e} < [24]\b', body):
            give(v, 'slot'); continue
        if re.search(rf'\b{e} = \((?:undefined2|ushort|short)\)\(\(uint\)(?:unaff|in)_\w+ >> 0x10\);', body):
            give(v, 'reg_hi'); continue
        m = re.search(rf'\b{e} = \((?:undefined2|ushort|short)\)\(\(uint\)\(?_?(\w+)\)? >> 0x10\);', body)
        if m and not GENERIC.match(m.group(1)):
            give(v, m.group(1) + '_hi'); continue
        m = re.search(rf'\b{e} = \((?:undefined2|ushort|short)\)_?(\w+);', body)
        if m and not GENERIC.match(m.group(1)) and not m.group(1).isdigit():
            give(v, m.group(1) + '_lo'); continue
        if re.search(rf'\b{e} = \*unit_ref;', body):
            give(v, 'unit_no'); continue
        if re.search(rf'\b{e} = \*state_ref;', body):
            give(v, 'state'); continue
        if re.search(rf'\b{e} = lmul32\(\);', body):
            give(v, 'col_offset'); continue
        m = re.search(rf'\b{e} = (?:\(\w+\s*\**\))?(\w+)\(', body)
        if m and m.group(1) in CALL_NAMES:
            give(v, CALL_NAMES[m.group(1)]); continue
        if re.search(rf'{e} = _screen_back;', body) and re.search(rf'_screen_back = {e};', body):
            give(v, 'saved_screen'); continue
        if re.search(rf'{e} = text_font;', body):
            give(v, 'saved_font'); continue
        if re.search(rf'{e} = clip_x_(min|max);', body):
            give(v, 'saved_' + re.search(rf'{e} = (clip_x_\w+);', body).group(1)); continue
        if loop_hi in ('6',) and 'hex_step' in body:
            give(v, 'dir'); continue
    return out


def uses(text, v, n=1):
    e = re.escape(v)
    hits = [l.strip() for l in text.splitlines()[1:] if re.search(rf'\b{e}\b', l) and not DECL.match(l)]
    return hits[:n]


def main():
    decomp, modules_txt, names_txt, module = sys.argv[1:5]
    review = '--review' in sys.argv
    mods = sd.parse_modules(modules_txt)
    taken = set()
    for l in open(names_txt):
        p = l.split()
        if len(p) >= 3 and p[0] in ('fn', 'var'):
            taken.add(p[2])
    total = 0
    for addr, name, text in sd.parse_functions(decomp):
        only = [int(x, 16) for x in __import__('os').environ.get('ONLY', '').split()]
        if (module != '*' and module_of(mods, addr) != module) or (only and addr not in only):
            continue
        got = propose(name, text, taken)
        for v, n in got.items():
            print(f'local 0x{addr:x} {v} {n}')
        total += len(got)
        if review:
            names = [DECL.match(l).group(1) for l in text.splitlines() if DECL.match(l)]
            names += re.findall(r'\b(param_\d+)\b', sd.signature(text) or '')
            left = [v for v in dict.fromkeys(names) if GENERIC.match(v) and v not in got]
            if left:
                print(f'#? {name} @0x{addr:x}: {sd.signature(text)}')
                for v in left:
                    print(f'#?   {v}: ' + ' | '.join(u[:100] for u in uses(text, v)))
    print(f'# {total} proposed', file=sys.stderr)


main()
