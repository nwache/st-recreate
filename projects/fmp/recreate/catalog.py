"""Every reconstructed FULL.PRG function: where it is, how the original is called, where its C lives.

One table for three consumers, so a function is added in one place:
  * atari/splice/splice.py builds the spliced FULL.PRG from it (stubs, jumps, C sources);
  * test/test_catalog.py runs each function's generated cases through the differential harness,
    decoding the arguments by `args`;
  * atari/splice/test_splice.py runs the same cases on the spliced program and the original.

The row's fields (args, result, regs, outs, splice, stop, irq) are the kit's: tools/recreate_kit/batch/schema.py.

Every function the program can reach is spliced (batch 126; atari/splice/reach.py proves it). The batch notes below
that call a function "host only" record why it stayed out at the time; a row still marked splice=False is one nothing
reaches once its callers are C, and says why on its row or in its note.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools"))
from recreate_kit.batch.schema import ARG_BYTES, RESULT_MASK, VARARGS, Function  # noqa: E402,F401  (re-exported)


FUNCTIONS = (
    Function("find_rect_at", 0x171fe, ("w", "w", "l"), "menu.c", result="w", native=True),
    Function("first_unit_of_type_in_list", 0x1f670, ("w", "l"), "ai_script.c", result="w", native=True),
    Function("remove_from_unit_list", 0x1f6b8, ("w", "l"), "ai_script.c", result="l", returns_zero=True, native=True),
    Function("find_ai_command", 0x1fe60, ("l", "w"), "ai_script.c", result="l", native=True),
    Function("append_ai_command", 0x1fe9e, ("l", "w", "rest"), "ai_script.c", result="l", native=True),
    Function("drop_first_ai_command", 0x1ff1e, ("l",), "ai_script.c", native=True),
    Function("trace_path", 0x20408, ("l", "l", "w", "l", "l", "w"), "ai_script.c", native=True),
    # hex geometry
    Function("hex_screen_x", 0x16932, ("w", "w"), "hex.c", result="w", native=True),
    Function("hex_screen_y", 0x1695c, ("w",), "hex.c", result="w", native=True),
    Function("center_view_on", 0x16972, ("w", "w"), "hex.c", native=True),
    Function("hex_distance", 0x16a22, ("w", "w", "w", "w"), "hex.c", result="w", native=True),
    Function("screen_to_hex", 0x16780, ("w", "w", "l", "l", "w"), "hex.c", native=True),
    Function("vector_octant", 0x10214, ("w", "w"), "game.c", result="l", native=True),
    Function("terrain_class", 0x1899a, ("w",), "board_setup.c", result="l", native=True),
    Function("hex_on_board", 0x18c9e, ("w", "w"), "board_setup.c", result="l", native=True),
    # cargo, unit lists, rect tables
    Function("str_length", 0x17a2c, ("l",), "units.c", result="w", native=True),
    Function("first_free_cargo_slot", 0x17a50, ("l",), "units.c", result="w", native=True),
    Function("compact_cargo", 0x17a82, ("l",), "units.c", native=True),
    Function("translate_rect_table", 0x17bd0, ("w", "w", "l", "l"), "units.c", native=True),
    Function("sort_unit_list", 0x17f8c, ("l",), "units.c", native=True),
    Function("count_unit_list", 0x17fe2, ("l",), "units.c", result="w", native=True),
    Function("unit_carries_ore", 0x20eaa, ("l",), "ai_tactics.c", result="l", native=True),
    Function("count_ore_aboard", 0x20f72, ("l",), "ai_tactics.c", result="w", native=True),
    Function("find_unit_of_type", 0x23b5a, ("w", "w"), "ai_tactics.c", result="w", native=True),
    Function("spend_action_point", 0x22808, (), "ai_tactics.c", native=True),
    Function("barge_slots_for", 0x1a14e, ("l",), "actions.c", result="w", native=True),
    Function("cargo_slot_of", 0x1af66, ("l", "w"), "actions.c", result="w", native=True),
    Function("hex_in_list", 0x1b27c, ("w", "w", "l"), "actions.c", result="l", native=True),
    Function("rotate_barge", 0x1b238, ("w",), "actions.c", native=True),
    Function("landing_site_taken", 0x1f104, ("w",), "ai_turn.c", result="l", native=True),
    Function("transporter_full", 0x248a6, ("l",), "ai_plan.c", result="l", native=True),
    Function("clear_ore_in_zone", 0x171c2, ("w",), "landing.c", native=True),
    Function("init_hex_flags", 0x18ab8, (), "board_setup.c", native=True),
    Function("trim_reserve", 0x18920, ("w",), "board_setup.c", native=True),
    Function("give_units", 0x1881a, ("w", "w", "w"), "board_setup.c", native=True),
    # players, turns, reserve
    Function("count_turrets_left", 0x13b06, ("w",), "combat.c", result="w", native=True),
    Function("ring_direction", 0x13ba2, ("w", "w", "w", "w"), "combat.c", result="w", native=True),
    Function("count_players", 0x1e0c2, (), "setup.c", native=True),
    Function("count_weather_layers", 0x1c700, ("w",), "dialogs.c", result="w", native=True),
    Function("count_reserve_units", 0x1599c, (), "panels.c", native=True),
    Function("min_cost_hex", 0x1655a, ("l", "l", "l"), "pathfind.c", result="w", native=True),
    Function("init_player_bits", 0x10f6e, (), "game.c", native=True),
    Function("reset_shots", 0x113a6, (), "game.c", native=True),
    Function("init_alliances", 0x11518, (), "game.c", native=True),
    Function("record_astronef_owners", 0x1159e, (), "game.c", native=True),
    # batch 3
    Function("tide_colours", 0x1b90e, (), "overview.c", native=True),
    Function("pak_entry", 0x1d7f8, ("l", "w"), "disk.c", result="l", native=True),
    Function("init_settings_record", 0x19304, ("l", "w"), "platform.c", native=True),
    Function("poll_select_input", 0x194e6, (), "platform.c", result="l", native=True),
    Function("edge_scroll", 0x1937e, ("w", "w"), "platform.c", result="w", native=True),
    Function("wait_select_released", 0x1951e, (), "platform.c", native=True),
    Function("list_ore_hexes", 0x1ff82, ("l",), "ai_script.c", result="w", native=True),
    Function("ai_command_done", 0x20ab4, ("l",), "ai_script.c", native=True),
    Function("hexes_adjacent", 0x16756, ("w", "w", "w", "w"), "hex.c", result="l", native=True),
    Function("nearby_site_taken", 0x1f136, ("w",), "ai_turn.c", result="l", native=True),
    Function("take_unit_from_reserve", 0x1a566, ("w", "l"), "actions.c", result="w", native=True),
    Function("score_count_ore", 0x25a4e, ("w",), "scores.c", result="w", native=True),
    Function("score_less", 0x25aac, ("l", "l"), "scores.c", result="l", native=True),
    Function("move_unit_temp", 0x247ee, ("l", "w"), "ai_plan.c", native=True),
    Function("restore_unit_pos", 0x24876, ("l",), "ai_plan.c", native=True),
    Function("ai_count_units_by_type", 0x20e06, ("w",), "ai_tactics.c", native=True),
    Function("ai_take_off_cost", 0x215d4, (), "ai_tactics.c", native=True),
    Function("in_shot_range", 0x22228, ("l", "w", "w", "w", "w"), "ai_tactics.c", result="l", native=True),
    Function("unit_empty", 0x20ee4, ("l",), "ai_tactics.c", result="l", native=True),
    Function("hexes_within_3", 0x2219e, ("w", "w", "l"), "ai_tactics.c", native=True),
    Function("save_player_state", 0x114b8, ("w",), "game.c", native=True),
    Function("load_player_view", 0x11442, ("w",), "game.c", native=True),
    Function("start_turn_timer", 0x1136e, (), "game.c", native=True),
    Function("return_zero", 0x11192, (), "game.c", result="l", native=True),
    Function("fill_player_unit_list", 0x1885e, ("w",), "board_setup.c", native=True),
    Function("hex_in_fire_range", 0x18e8e, ("w", "w", "w"), "board_setup.c", result="l", native=True),
    Function("ready_shooter", 0x13f78, ("w", "w"), "combat.c", result="w", native=True),
    Function("unit_at_screen", 0x13b52, ("w", "w", "l", "l", "w"), "combat.c", result="l", native=True),
    Function("copy_sprite", 0x1e07a, ("l", "l"), "setup.c", native=True),
    # batch 4
    Function("nop_stub", 0x289c2, (), "gfx.c", native=True),
    Function("set_clip_y", 0x28982, ("w", "w"), "gfx.c", native=True),
    Function("set_clip_rows", 0x2899a, ("w", "w"), "gfx.c", native=True),
    Function("sfx_none", 0x257ea, (), "sound.c", native=True),
    Function("wait_input_released", 0x19546, (), "platform.c", native=True),
    Function("disable_keyclick_sv", 0x192ec, (), "platform.c", native=True),
    Function("find_own_turret_hex", 0x204b0, ("w", "l", "l"), "ai_script.c", result="l", native=True),
    Function("ai_best_target", 0x2052e, ("l", "l", "l", "l"), "ai_script.c", result="w", native=True),
    Function("sort_scores", 0x25b18, ("l",), "scores.c", native=True),
    Function("score_count_units", 0x259ce, ("w",), "scores.c", result="w", native=True),
    Function("ai_unit_value", 0x22762, ("l",), "ai_tactics.c", result="w", native=True),
    Function("in_fire_range", 0x13fd2, ("l", "w", "w", "w", "w", "w"), "combat.c", result="l", native=True),
    Function("can_fire_at", 0x13e74, ("w", "w", "w", "w", "w"), "combat.c", result="l", native=True),
    Function("hex_step_on_board", 0x1685a, ("w", "w", "w"), "hex.c", result="l", native=True),
    Function("place_initial_ore", 0x17138, (), "landing.c", native=True),
    Function("fixup_font_glyphs", 0x115e0, (), "menu.c", native=True),
    # batch 5
    Function("crt_memmove", 0x28dcc, ("l", "l", "w"), "crt0.c", native=True),
    Function("crt_memset", 0x28df6, ("l", "w", "w"), "crt0.c", native=True),   # likewise
    Function("destroy_unit", 0x1a70e, ("w",), "actions.c", native=True),
    Function("sink_unit", 0x23b9a, ("w",), "ai_tactics.c", native=True),
    Function("init_unit_table", 0x18686, (), "board_setup.c", native=True),
    Function("reset_game_state", 0x1096a, (), "game.c", native=True),
    Function("mark_fire_zone", 0x19188, ("l",), "board_setup.c", native=True),
    Function("hexes_in_range", 0x18ce2, ("w", "w", "w", "w", "w", "w", "w"), "board_setup.c", result="w", native=True),
    Function("build_fire_coverage_map", 0x18b0a, ("w", "l"), "board_setup.c", native=True),
    Function("apply_tide_to_board", 0x189b2, (), "board_setup.c", native=True),
    Function("compute_scores", 0x25b7c, (), "scores.c", native=True),
    Function("pack_bytes", 0x1d644, ("l", "l", "w"), "disk.c", result="l", native=True),
    Function("unpack_bytes", 0x1d66c, ("l", "l", "w"), "disk.c", result="l", native=True),
    Function("ai_find_shooters", 0x2229c, ("w", "l", "w"), "ai_tactics.c", result="w", native=True),
    Function("ai_find_carriers", 0x24674, ("w", "l"), "ai_plan.c", result="w", native=True),
    Function("pick_up_at", 0x17c2e, ("w", "w", "w"), "units.c", result="w", native=True),
    # batch 6: hex_step / random16 / hex_flags_clear and the neighbour scans built on them
    Function("hex_step", 0x1682a, ("l", "l", "w"), "hex.c", native=True),
    Function("hex_direction_to", 0x169be, ("w", "w", "w", "w"), "hex.c", result="w", native=True),
    Function("hex_flags_clear", 0x16aa4, ("w", "w", "w"), "hex.c", result="l", native=True),
    Function("random16", 0x26548, (), "screen.c", result="l", native=True),
    Function("randomize_tides", 0x1140a, (), "game.c", native=True),
    Function("collect_neighbour_hexes", 0x1119c, ("w", "w", "w", "w", "l"), "game.c", result="l", native=True),
    Function("unit_neighbour_hexes", 0x11212, ("l", "l", "w"), "game.c", native=True),
    Function("update_unit_stuck_flags", 0x10e78, ("w",), "game.c", native=True),
    Function("update_others_stuck_flags", 0x10f32, ("w",), "game.c", native=True),
    Function("neighbour_list", 0x203d6, ("w", "w", "l"), "ai_script.c", result="l", native=True),
    Function("check_coast_hex", 0x17aee, ("w", "w", "w"), "units.c", result="l", native=True),
    Function("hex_touches_land", 0x18142, ("w", "w"), "units.c", result="l", native=True),
    Function("hex_touches_zone", 0x181e6, ("w", "w", "w"), "units.c", result="l", native=True),
    Function("clear_zone_overlay", 0x1825e, ("w",), "units.c", native=True),
    Function("build_zone_overlay", 0x182d6, (), "units.c", native=True),
    Function("count_adjacent_combat_units", 0x18f22, ("w", "w", "w", "l"), "board_setup.c", result="w", native=True),
    Function("has_adjacent_mountain_tank", 0x22a3c, ("w", "w", "w"), "ai_tactics.c", result="w", native=True),
    Function("check_mountain_tanks", 0x22afa, ("w", "w"), "ai_tactics.c", result="w", native=True),
    Function("sum_take_off_cost", 0x20f1a, (), "ai_tactics.c", result="w", native=True),
    Function("orient_astronef", 0x1f17a, ("l",), "ai_turn.c", native=True),
    Function("find_capturable_astronef", 0x13a70, ("w", "w"), "combat.c", result="w", native=True),
    Function("change_unit_owner", 0x1a7a2, ("l", "w", "w"), "actions.c", native=True),
    # batch 7: the move graph and its search, pontoon chains, taking an item off a hex
    Function("path_search", 0x16474, ("l", "l", "w", "l", "l"), "pathfind.c", native=True),
    Function("build_move_graph", 0x165a4, ("w", "l", "l"), "pathfind.c", result="w", native=True),
    Function("update_move_graph_around", 0x16634, ("w", "w", "w", "l", "l"), "pathfind.c", native=True),
    Function("adjacent_pontoon", 0x180a0, ("w", "w"), "units.c", result="l", native=True),
    Function("drop_unconnected_pontoons", 0x18010, (), "units.c", native=True),
    Function("hex_holds", 0x1b2b6, ("w", "w", "w"), "actions.c", result="l", native=True),
    Function("take_from_hex", 0x1995e, ("w", "w", "w", "w"), "actions.c", result="w", native=True),
    Function("begin_unit_list_view", 0x10006, ("w", "w", "l", "l", "l"), "game.c", result="l", native=True),
    Function("init_dissolve_order", 0x14b3a, (), "board_view.c", native=True),
    # batch 8: the string library, the AI's move graphs, firing after a step, pointer moves
    Function("crt_strncat", 0x28e10, ("l", "l", "w"), "crt0.c", result="l", native=True),
    Function("crt_strcat", 0x28e0a, ("l", "l"), "crt0.c", result="l", native=True),
    Function("crt_strcpy", 0x28e34, ("l", "l"), "crt0.c", result="l", native=True),
    Function("crt_strlen", 0x28e44, ("l",), "crt0.c", result="l", native=True),
    Function("crt_memswap", 0x28e56, ("l", "l", "w"), "crt0.c", native=True),
    Function("ai_build_move_graphs", 0x2162e, (), "ai_tactics.c", native=True),
    Function("count_combat_units_next_to_pair", 0x18fec, ("w", "w", "w", "w", "w", "l"), "board_setup.c", result="w", native=True),
    Function("check_fire_single", 0x14080, ("w", "w", "w", "w", "w", "w", "w", "l"), "combat.c", result="w", native=True),
    Function("check_fire_pair", 0x14254, ("w", "w", "w", "w", "w", "w", "w", "w", "w", "w", "l"), "combat.c", result="w", native=True),
    Function("move_mouse_one_hex", 0x1465c, ("w",), "board_view.c", native=True),
    Function("minimap_click_to_view", 0x1c0d4, ("w", "w"), "board_view.c", native=True),
    # batch 9: screen copies, the cursor's background, the sample player's control words
    Function("copy_160_byte_blocks", 0x28636, ("l", "l", "w"), "gfx.c", native=True),
    Function("copy_32000_bytes", 0x28620, ("l", "l"), "gfx.c", native=True),
    Function("get_pixel", 0x2868c, ("w", "w"), "gfx.c", result="w", native=True),
    Function("save_cursor_background", 0x26b16, (), "cursor.c", native=True),
    Function("restore_cursor_background", 0x26b5e, (), "cursor.c", native=True),
    Function("set_mouse_hidden", 0x26c3c, ("w",), "cursor.c", native=True),
    Function("stop_sample", 0x24a24, (), "sound.c", native=True),
    Function("rewind_sample", 0x24a0e, (), "sound.c", native=True),
    Function("stop_looping_sample", 0x249f2, (), "sound.c", native=True),
    Function("stop_music", 0x26000, (), "sound.c", native=True),
    # batch 10: the sprite engine (with blit_sprite_clipped, its register-glue tail)
    Function("draw_sprite", 0x2810c, ("w", "w", "w", "l", "l"), "gfx.c", native=True),
    Function("draw_sprite_bottom", 0x28156, ("w", "w", "w", "l", "l"), "gfx.c", native=True),
    # batch 11: sprite drawers on draw_sprite, the setup emblems, the unit info view
    Function("draw_number_sprites", 0x1a2aa, ("w", "w", "w"), "panels.c", native=True),
    Function("draw_timer", 0x15c1a, ("w", "w"), "panels.c", native=True),
    Function("draw_action_points", 0x15c86, ("w", "w"), "panels.c", native=True),
    Function("draw_message_bar", 0x15d4c, ("w", "w", "w"), "panels.c", native=True),
    Function("draw_setup_icons", 0x1df78, ("w",), "setup.c", native=True),
    Function("draw_chosen_emblems", 0x1dfce, (), "setup.c", native=True),
    Function("pick_computer_opponent", 0x1e024, ("w", "w"), "setup.c", native=True),
    Function("show_unit_info", 0x10058, ("w", "w", "l"), "game.c", result="l", native=True),
    # batch 12: plot_pixel, the game-state walker, the .PAK decompressor, the ore run (frame arrays: frame.h)
    Function("plot_pixel", 0x18532, ("w", "w", "w"), "board_setup.c", native=True),
    Function("walk_game_state", 0x1d6bc, ("l", "l"), "disk.c", result="l", native=True),
    Function("pack_game_state", 0x1d694, (), "disk.c", result="l", native=True),
    Function("unpack_game_state", 0x1d6a8, (), "disk.c", result="l", native=True),
    Function("decompress_pak_data", 0x27682, ("l", "l", "l"), "pak.c", native=True),
    Function("ai_plan_ore_run", 0x205e0, ("l",), "ai_script.c", result="l", native=True),
    # batch 13: the TOS bindings, on the kit's trap model (include/tos.h)
    Function("xbios_physbase", 0x277c6, (), "tos.c", result="l", native=True),
    Function("xbios_logbase", 0x277da, (), "tos.c", result="l", native=True),
    Function("xbios_getrez", 0x277ee, (), "tos.c", result="l", native=True),
    Function("xbios_setscreen", 0x27802, ("l", "l", "w"), "tos.c", result="l", native=True),
    Function("xbios_setpalette", 0x27824, ("l",), "tos.c", result="l", native=True),
    Function("xbios_setcolor", 0x2783c, ("w", "w"), "tos.c", result="l", native=True),
    Function("gemdos_malloc_largest", 0x27858, (), "tos.c", result="l", native=True),
    Function("gemdos_malloc", 0x27870, ("l",), "tos.c", result="l", native=True),
    Function("gemdos_mfree", 0x27888, ("l",), "tos.c", result="l", native=True),
    Function("gemdos_mshrink", 0x278a0, ("l", "l"), "tos.c", result="l", native=True),
    Function("xbios_vsync", 0x278c0, (), "tos.c", result="l", native=True),
    Function("gemdos_super", 0x278d4, ("l",), "tos.c", result="l", native=True),
    Function("xbios_random", 0x27908, (), "tos.c", result="l", native=True),
    Function("gemdos_fdelete", 0x2795a, ("l",), "tos.c", result="l", native=True),
    Function("gemdos_fseek", 0x27972, ("l", "w", "w"), "tos.c", result="l", native=True),
    Function("gemdos_fcreate", 0x289ca, ("l", "w"), "tos.c", result="l", native=True),
    Function("gemdos_fopen", 0x289e6, ("l", "w"), "tos.c", result="l", native=True),
    Function("gemdos_fclose", 0x28a02, ("w",), "tos.c", result="l", native=True),
    Function("gemdos_fread", 0x28a1a, ("w", "l", "l"), "tos.c", result="l", native=True),
    Function("gemdos_fwrite", 0x28a3c, ("w", "l", "l"), "tos.c", result="l", native=True),
    Function("gemdos_fcreate_alt", 0x28a5e, ("l", "w"), "tos.c", result="l", native=True),
    Function("gemdos_fopen_alt", 0x28a7a, ("l", "w"), "tos.c", result="l", native=True),
    Function("gemdos_fclose_alt", 0x28a96, ("w",), "tos.c", result="l", native=True),
    Function("gemdos_fread_alt", 0x28aae, ("w", "l", "l"), "tos.c", result="l", native=True),
    Function("gemdos_fwrite_alt", 0x28ad0, ("w", "l", "l"), "tos.c", result="l", native=True),
    Function("gemdos_fdelete_alt", 0x28af2, ("l",), "tos.c", result="l", native=True),
    Function("dos_close", 0x28c0c, ("l",), "tos.c", result="l", native=True),
    Function("dos_read", 0x28c28, ("l", "l", "l"), "tos.c", result="l", native=True),
    Function("dos_write", 0x28c4e, ("l", "l", "l"), "tos.c", result="l", native=True),
    # batch 14: the file and wait helpers on the bindings
    Function("wait_2s", 0x11b7e, (), "game.c", native=True),
    Function("wait_click_or_4s", 0x10450, (), "game.c", native=True),
    Function("game_disk_present", 0x1d238, (), "dialogs.c", result="l", native=True),
    Function("load_file", 0x19414, ("l", "l"), "platform.c", result="l", native=True),
    Function("unload_music", 0x26088, (), "sound.c", native=True),
    Function("alloc_path_maps", 0x163bc, (), "pathfind.c", native=True),
    Function("load_pak_resource", 0x2657e, ("l", "l"), "screen.c", result="l", native=True),
    Function("transfer_game_file", 0x1d510, ("l", "l", "l"), "disk.c", result="l", native=True),
    Function("save_game_file", 0x1d4ba, ("l",), "disk.c", result="w", native=True),
    Function("load_game_file", 0x1d4e0, ("l",), "disk.c", result="w", native=True),
    # batch 15: the rectangle fill (asm, self-modifying) and the horizontal clip
    Function("fill_rect", 0x286dc, ("w", "w", "w", "w", "w"), "gfx.c", native=True),
    Function("set_clip_x", 0x2896a, ("w", "w"), "gfx.c", native=True),
    # batch 16: the unit info panels
    Function("draw_panel_frame", 0x15474, ("w", "w", "l"), "panels.c", native=True),
    Function("draw_combat_unit_panel", 0x154e4, ("w", "w", "l"), "panels.c", native=True),
    Function("draw_crab_panel", 0x15542, ("w", "w", "l"), "panels.c", native=True),
    Function("draw_layer_panel", 0x15626, ("w", "w", "l"), "panels.c", native=True),
    Function("draw_barge_panel", 0x15706, ("w", "w", "l"), "panels.c", native=True),
    # batch 17: the resource loaders
    Function("load_sprites", 0x23bea, (), "sprites.c", native=True),
    Function("show_pak_screen", 0x118a8, ("l",), "menu.c", native=True),
    Function("load_music", 0x26012, (), "sound.c", native=True),
    # batch 18: the 8x8 font renderer (draw_char, register glue, through draw_char_at) and the text colours
    Function("draw_char_at", 0x26fcc, ("w", "w", "l", "w"), "text.c", result="l", native=True),
    Function("set_text_colours", 0x26f7c, ("w", "w"), "text.c", native=True),
    # batch 19: the number and text drawers on draw_char_at
    Function("draw_two_digits", 0x25dfc, ("w", "w", "w"), "text.c", native=True),
    Function("draw_turn_number", 0x15cf2, ("w", "w"), "text.c", native=True),
    Function("draw_hex_number", 0x14742, ("w", "w", "w"), "text.c", native=True),
    Function("draw_text_cells", 0x1e9b2, ("w", "w", "w", "w", "l"), "text.c", native=True),
    Function("draw_text_transparent", 0x1ea0a, ("w", "w", "w", "l"), "text.c", native=True),
    # batch 20: the path numbers, the computer players' slots, the zone overlay, the astronef panel
    Function("draw_path_numbers", 0x146ee, ("w",), "text.c", native=True),
    Function("draw_computer_player_slots", 0x1cc22, (), "dialogs.c", native=True),
    Function("draw_zone_overlay", 0x15eb2, ("w", "w"), "panels.c", native=True),
    Function("draw_astronef_panel", 0x15804, ("w", "w", "l", "w"), "panels.c", native=True),
    # batch 21: gprintf (its varargs walked through the image: "rest_at")
    Function("gprintf", 0x26d66, ("w", "w", "l", "l", "rest_at"), "text.c", result="l", native=True),
    # batch 22: the first gprintf callers
    Function("draw_file_title", 0x1e362, ("l",), "files.c", native=True),
    Function("draw_owned_astronef_slots", 0x1cf1c, (), "dialogs.c", native=True),
    Function("draw_tide_forecast", 0x1c746, ("w", "w"), "dialogs.c", native=True),
    # batch 23: a score row and the landing marker
    Function("draw_score_row", 0x25c6a, ("w", "w", "w", "w"), "text.c", native=True),
    Function("draw_landing_marker", 0x16f10, ("w", "w", "w", "w"), "landing.c", native=True),
    # batch 24: the status panel
    Function("draw_status_panel", 0x159fc, ("w", "w", "w"), "panels.c", native=True),
    # batch 25: the message bar text, the blank input field, the selected unit's panel
    Function("draw_blank_field", 0x1ea5c, ("w", "w", "w", "w", "l"), "files.c", native=True),
    Function("show_message_at", 0x170c4, ("l", "w"), "text.c", native=True),
    Function("show_message", 0x170b0, ("l",), "text.c", native=True),
    Function("draw_selected_unit_panel", 0x1a19c, ("w", "w", "w", "w"), "panels.c", native=True),
    # batch 26: on the 32-bit helpers (lmul32 / lmod_signed, folded into C's * and %)
    Function("remove_item_at", 0x17e00, ("l",), "actions.c", native=True),
    Function("destroy_item_at", 0x1a5d4, ("w", "w", "w"), "actions.c", native=True),
    Function("compact_player_slots", 0x1e0f0, (), "setup.c", native=True),
    # batch 27: the overview's legend
    Function("draw_overview_legend", 0x1b38e, (), "overview.c", native=True),
    Function("draw_overview_frame", 0x1be38, (), "overview.c", native=True),
    # batch 28: the dissolve transition, the kind-5 computer's sinking of a human unit
    Function("dissolve_screen", 0x14bd8, ("l", "l"), "board_view.c", native=True),
    Function("ai_kind5_sink_human_unit", 0x23a2c, (), "ai_tactics.c", native=True),
    # batch 29: draw_hline on fill_rect's span code, the cursor shape, the action mode
    Function("draw_hline", 0x27e96, ("w", "w", "w", "w"), "gfx.c", native=True),
    Function("set_mouse_cursor_shape", 0x26adc, ("w", "l"), "cursor.c", result="l", native=True),
    Function("set_action_mode", 0x113d8, ("w",), "game.c", native=True),
    # batch 30: strip_extension, the minimap
    Function("strip_extension", 0x1e3d6, ("l", "l"), "files.c", result="l", native=True),
    Function("draw_minimap", 0x1b5d0, (), "overview.c", native=True),
    # batch 31: two loaders, the overview, the mouse clamp, the file list page, firing at a target
    Function("load_sounds", 0x255b8, (), "sound.c", native=True),
    Function("load_cadre", 0x23c88, (), "sprites.c", native=True),
    Function("draw_overview", 0x1b590, ("w",), "overview.c", native=True),
    Function("clamp_mouse_position", 0x267de, (), "cursor.c", native=True),
    Function("draw_file_list_page", 0x1e4e8, ("w", "w", "w", "w", "l"), "files.c", native=True),
    Function("fire_at_target", 0x1448e, ("w", "w", "w", "w", "w"), "combat.c", native=True),
    # batch 32: draw_line and its callers
    Function("draw_line", 0x27b04, ("w", "w", "w", "w", "w"), "gfx.c", native=True),
    Function("draw_rect", 0x27a88, ("w", "w", "w", "w", "w"), "gfx.c", native=True),
    Function("draw_hex_outline", 0x15f6a, ("w", "w", "w"), "panels.c", native=True),
    Function("flash_menu_button", 0x11b9a, ("w",), "menu.c", native=True),
    Function("draw_tile32_aligned", 0x16062, ("w", "w", "w", "l", "l"), "gfx.c", native=True),
    Function("draw_tile16_aligned", 0x16138, ("w", "w", "w", "l", "l"), "gfx.c", native=True),
    # batch 33: the unit icon
    Function("draw_unit_icon", 0x15004, ("w", "w", "w", "l"), "panels.c", native=True),
    Function("draw_board_units", 0x1490e, ("w", "w"), "panels.c", native=True),
    Function("draw_terrain", 0x1480a, ("l", "w", "w", "w"), "panels.c", native=True),
    Function("render_view_to_buffer", 0x1c1a0, (), "panels.c", native=True),
    # batch 34: the AI planners
    Function("ai_plan_astronef_capture", 0x2374e, ("l",), "ai_tactics.c", result="w", native=True),
    Function("ai_plan_capture", 0x22cde, ("l", "l"), "ai_tactics.c", result="w", native=True),
    # batch 35
    Function("ai_plan_shot_at", 0x2176c, ("l", "l"), "ai_tactics.c", result="w", native=True),
    # batch 36: the planners' drivers
    Function("ai_try_attack", 0x21696, (), "ai_tactics.c", result="w", native=True),
    Function("ai_try_capture", 0x22bac, (), "ai_tactics.c", result="w", native=True),
    # batch 37: the input waits, on the kit's scheduled writes (host only: the splice moves their wait sites)
    Function("wait_for_press", 0x1952e, (), "platform.c", native=True),
    Function("input_text_field", 0x1eaae, ("l", "w", "w", "w"), "files.c", result="w", native=True),
    # batch 38: swap_screens (its trap #5 handler on the host; on target the C traps) and its callers
    Function("swap_screens", 0x26a4a, (), "screen.c", splice=False, native=True),   # 4 bytes: no room for a jump
    Function("swap_screens_trap5", 0x26a7e, (), "screen.c", irq=True, native=True),   # its trap #5 handler, an exception
    Function("redraw_board", 0x14fb8, (), "panels.c", native=True),
    Function("show_player_banner", 0x1704e, (), "text.c", native=True),
    Function("show_round_banner", 0x10580, (), "text.c", native=True),
    Function("computer_view_update", 0x1eca4, (), "overview.c", native=True),
    # batch 39: more of swap_screens' callers
    Function("begin_player_turn", 0x10888, ("w",), "game.c", native=True),
    Function("draw_scores", 0x25c04, (), "scores.c", native=True),
    Function("ai_rebuild_turrets", 0x20d60, (), "ai_turn.c", native=True),
    Function("show_message_wait", 0x1ec4e, ("l",), "text.c", native=True),   # its waits' sites move, spliced
    Function("draw_main_menu", 0x11828, (), "menu.c", native=True),
    Function("animate_shutter_players", 0x1cbb6, ("w",), "dialogs.c", native=True),
    Function("animate_shutter_astronefs", 0x1d1ce, ("w",), "dialogs.c", native=True),
    # batch 40: the view's animations and looks
    Function("scroll_view_to", 0x18382, ("w", "w", "w", "w"), "panels.c", result="w", native=True),
    Function("animate_path", 0x18442, ("w", "w", "w", "w", "l", "l", "w"), "panels.c", result="l", native=True),
    Function("show_hex_terrain", 0x15dce, ("w", "w"), "panels.c", native=True),
    Function("look_at_board", 0x14eac, (), "panels.c", result="w", native=True),
    # batch 41: the credits, the set-up screen, the disk prompts
    Function("show_credits", 0x11902, (), "menu.c", native=True),
    Function("draw_setup_screen", 0x1ddb8, ("w", "w", "w"), "setup.c", native=True),
    Function("prompt_insert_disk", 0x1d2d0, ("l", "w"), "dialogs.c", native=True),
    Function("prompt_game_disk", 0x1d29e, (), "dialogs.c", native=True),
    # batch 42: the panel drags (host only: their loops poll through poll_select_input's moved site)
    Function("drag_unit_panel", 0x1afa0, ("w", "l", "l", "w", "w", "w"), "panels.c", native=True),
    Function("drag_status_panel", 0x1b08e, ("l", "l", "w", "w", "w", "w", "w", "w", "w"), "panels.c", native=True),
    Function("handle_unit_panel_click", 0x1b184, ("w", "l", "l", "l", "w", "w"), "panels.c", result="w", native=True),
    # batch 43: the overview screen (host only: its polls and waits go through the scheduled-write model)
    Function("overview_screen", 0x1b952, (), "overview.c", native=True),
    # batch 44: the sample player's MFP and YM2149 glue (supervisor code; the kit's hardware-write and PSG ledgers)
    Function("enable_timer_a", 0x254a4, (), "sound.c", native=True),
    Function("ym_silence_all", 0x254be, (), "sound.c", native=True),
    Function("restore_mfp_state", 0x2552a, (), "sound.c", native=True),
    # batch 45: the supervisor installers' vector and VBL-queue stores
    Function("install_mouse_vbl_sv", 0x26c18, (), "cursor.c", native=True),
    Function("remove_mouse_vbl_sv", 0x26c32, (), "cursor.c", native=True),
    Function("install_timer_c_sv", 0x19600, (), "platform.c", native=True),
    Function("remove_timer_c_sv", 0x19616, (), "platform.c", native=True),
    # batch 46: the turn loop's hotkeys (host only: its key waits go through the scheduled-write model)
    Function("handle_hotkeys", 0x14cb8, (), "game.c", result="l", native=True),
    # batch 47: AmigaDOS Open, the text cursor, the etv_timer shim's vector
    Function("dos_open", 0x28ba8, ("l", "l"), "tos.c", result="l", native=True),
    Function("hide_text_cursor", 0x192d4, (), "platform.c", native=True),
    Function("install_timer_c_etv_sv", 0x2648c, (), "platform.c", native=True),
    Function("remove_timer_c_etv_sv", 0x264ba, (), "platform.c", native=True),
    # batch 48: the 32-bit arithmetic glue (d0, d1 in; d0 out), whose callers' C uses * / %; host only (register ABI)
    Function("lmul32", 0x28da8, ("l", "l"), "arith.c", result="l", splice=False, regs=("d0", "d1"), native=True),
    Function("udivmod32", 0x28d58, ("l", "l"), "arith.c", result="l", splice=False, regs=("d0", "d1"), outs=("d1",), native=True),
    Function("udiv32", 0x28d4e, ("l", "l"), "arith.c", result="l", splice=False, regs=("d0", "d1"), native=True),
    Function("umod32", 0x28d42, ("l", "l"), "arith.c", result="l", splice=False, regs=("d0", "d1"), native=True),
    Function("ldiv_signed", 0x28d00, ("l", "l"), "arith.c", result="l", splice=False, regs=("d0", "d1"), native=True),
    Function("lmod_signed", 0x28d28, ("l", "l"), "arith.c", result="l", splice=False, regs=("d0", "d1"), native=True),
    # batch 49: more register glue -- gprintf's digit helpers, Timer A's rate and vector
    Function("emit_decimal_digit", 0x26f6c, ("l", "l", "l"), "text.c", result="l", splice=False, regs=("d0", "d1", "a5"), native=True),
    Function("parse_hex_digit", 0x26e9c, ("l",), "text.c", result="w", splice=False, regs=("a4",), native=True),
    Function("set_timer_a_rate", 0x25470, ("l",), "sound.c", splice=False, regs=("d0",), native=True),
    Function("set_timer_a_vector", 0x25462, ("l",), "sound.c", splice=False, regs=("a0",), native=True),
    # batch 50: the mouse cursor's VBL routine and its drawer (d5 the plane mask, register glue: host only)
    Function("draw_cursor_sprite", 0x26b86, ("l",), "cursor.c", splice=False, regs=("d5",), native=True),
    Function("mouse_cursor_vbl", 0x26c88, (), "cursor.c", native=True),
    # batch 51: register glue with several result registers (catalog `outs`)
    Function("colour_to_plane_masks", 0x26ff8, ("l",), "text.c", splice=False, regs=("d0",), outs=("d1", "d2", "d3", "d4"), native=True),
    # batch 52: the font renderer's register entry and gprintf's string loop (glue, host only)
    Function("draw_char", 0x2702a, ("w", "l", "l", "w", "w"), "text.c", splice=False, regs=("d0", "a0", "a1", "a2", "a3"), native=True),
    Function("gprintf_string", 0x26f54, ("l", "l", "l", "l", "w"), "text.c", splice=False, regs=("a5", "a0", "a1", "a2", "a3"), native=True),
    # batch 53: gprintf's number directives' entries (glue, host only)
    Function("gprintf_word3", 0x26ed0, ("l", "l", "l", "w"), "text.c", splice=False, regs=("a0", "a1", "a2", "a3"), native=True),
    Function("gprintf_word5", 0x26eea, ("l", "l", "l", "w"), "text.c", splice=False, regs=("a0", "a1", "a2", "a3"), native=True),
    Function("gprintf_long6", 0x26eae, ("l", "l", "l", "w"), "text.c", splice=False, regs=("a0", "a1", "a2", "a3"), native=True),
    # batch 54: the keyboard-mouse VBL routine
    Function("ikbd_vbl", 0x267b4, (), "cursor.c", native=True),
    # batch 55: the sprite engine's blitter by its registers (glue, host only)
    Function("blit_sprite_clipped", 0x2832a, ("l", "l", "w", "w", "w", "l"), "gfx.c", splice=False,
             regs=("a0", "a1", "a2", "a3", "d4", "d5"), native=True),
    # batch 56: Supexec (the oracle runs the routine nested; the C calls its C)
    Function("xbios_supexec", 0x2791c, ("l",), "tos.c", native=True),   # d0: the routine's leftover, which no caller reads
    Function("install_timer_c", 0x194be, (), "platform.c", native=True),
    Function("remove_timer_c", 0x194d2, (), "platform.c", native=True),
    Function("init_mouse_cursor", 0x26d2e, (), "cursor.c", native=True),
    Function("remove_mouse_cursor", 0x26d52, (), "cursor.c", native=True),
    # batch 57: the MFP state the sample player saves (the kit's opt-in MFP read slots)
    Function("save_mfp_state", 0x25560, (), "sound.c", native=True),
    # batch 58: the sample player's two starts (supervisor; on the MFP read slots and the hardware / PSG ledgers)
    Function("start_sample_sv", 0x24a38, (), "sound.c", native=True),
    Function("start_music_sv", 0x24a9e, (), "sound.c", native=True),
    # batch 59: play_sample (its waits on sample_playing at the original's sites), start_music
    Function("play_sample", 0x24918, ("l", "l", "w", "w", "w", "w", "w", "w"), "sound.c", native=True),
    Function("start_music", 0x25fde, ("l",), "sound.c", native=True),
    # batch 60: the sound effects (play_sample with wait_mode 1; cases with no sample playing, so no wait)
    Function("sfx_00", 0x255dc, (), "sound.c", native=True),
    Function("sfx_08", 0x25606, (), "sound.c", native=True),
    Function("sfx_07", 0x25632, (), "sound.c", native=True),
    Function("sfx_10", 0x25662, (), "sound.c", native=True),
    Function("sfx_02", 0x2568e, (), "sound.c", native=True),
    Function("sfx_04", 0x256ba, (), "sound.c", native=True),
    Function("sfx_04_b", 0x256e6, (), "sound.c", native=True),
    Function("sfx_09", 0x25712, (), "sound.c", native=True),
    Function("sfx_09_b", 0x25744, (), "sound.c", native=True),
    Function("sfx_loop", 0x25776, ("w",), "sound.c", native=True),
    Function("sfx_11", 0x257be, (), "sound.c", native=True),
    Function("sfx_01", 0x257f2, (), "sound.c", native=True),
    Function("sfx_3_plus", 0x2581e, ("w",), "sound.c", native=True),
    Function("sfx_12", 0x25866, (), "sound.c", native=True),
    Function("sfx_12_b", 0x25896, (), "sound.c", native=True),
    Function("sfx_12_short", 0x258c6, (), "sound.c", native=True),
    Function("sfx_12_short_b", 0x258f8, (), "sound.c", native=True),
    Function("sfx_13", 0x2592a, (), "sound.c", native=True),
    # batch 61: the first sfx_* callers
    Function("play_move_sound", 0x1b354, ("w", "w", "w"), "actions.c", native=True),
    Function("draw_tide_banner", 0x1028e, ("w", "l"), "game.c", native=True),
    Function("animate_shot", 0x20c74, ("w", "w"), "panels.c", native=True),
    # batch 62: setting a unit down, loading ore, building a unit into a hold
    Function("can_drop_at", 0x17d2a, ("w", "w", "w"), "units.c", result="w", native=True),
    Function("build_unit", 0x17e4c, ("l", "w", "w", "w"), "units.c", native=True),
    Function("load_ore_into", 0x19e08, ("w", "l"), "actions.c", result="w", native=True),
    # batch 63: a unit driven aboard a transporter
    Function("load_unit_into", 0x19f04, ("w", "l"), "actions.c", result="w", native=True),
    # batch 64: an item put down at a hex, or into a transporter there
    Function("place_item_at", 0x19b14, ("w", "w", "w", "w", "w"), "actions.c", result="w", native=True),
    # batch 65: the tide applied, the carried item finished with
    Function("apply_tide", 0x10250, ("w",), "game.c", native=True),
    Function("end_unit_action", 0x13c18, (), "actions.c", native=True),
    # batch 66: deselecting, a click while moving a unit
    Function("deselect_unit", 0x13ce8, ("w",), "actions.c", native=True),
    Function("handle_crab_click", 0x196ee, ("l", "l", "l", "l", "w", "w"), "actions.c", native=True),
    # batch 67: a layer's click (transporter_click shared with the crab's)
    Function("handle_layer_click", 0x1a304, ("l", "l", "l", "l", "w", "w"), "actions.c", native=True),
    # batch 68: a barge's click
    Function("handle_barge_click", 0x1a848, ("l", "l", "l", "l", "w", "w", "w"), "actions.c", native=True),
    # batch 69: an astronef's click
    Function("handle_astronef_click", 0x1ab62, ("l", "l", "l", "l", "l", "w", "w", "w"), "actions.c", native=True),
    # batch 70: a unit's move animated along its path
    Function("animate_unit_move", 0x1c1e4, ("w", "w", "l", "l"), "panels.c", native=True),
    # batch 71: the AI's movers
    Function("ai_move_barge", 0x200d2, ("l", "w", "w", "w", "l", "l"), "ai_script.c", native=True),
    Function("ai_move_unit_along", 0x2030e, ("l", "w", "w", "w", "l", "l"), "ai_script.c", native=True),
    # batch 72: the tide forecast (host only: its waits poll poll_select_input's site, which the splice moves)
    Function("tide_forecast_screen", 0x1c538, (), "dialogs.c", native=True),
    # batch 73: an alliance offered (host only, as batch 72)
    Function("propose_alliance", 0x1ccae, (), "dialogs.c", native=True),
    # batch 74: the astronefs chosen under the shutter (host only, as batch 72)
    Function("choose_owned_astronef", 0x1d012, (), "dialogs.c", result="w", native=True),
    # batch 75: the take-off question (host only, as batch 72)
    Function("astronef_dialog", 0x1c8a6, (), "dialogs.c", result="w", native=True),
    Function("ask_take_off", 0x1116e, ("w",), "dialogs.c", result="w", native=True),
    # batch 76: a computer player's deployment from its .dep file (cases do not animate: the landing's two sample
    # starts in one run are beyond the hardware model)
    Function("computer_deploy", 0x1f1f6, ("w", "w", "w"), "ai_turn.c", result="l", native=True),
    # batch 77: an astronef takes off (host only: its sample wait polls a site the splice moves, and the original
    # hands animate_path a register it never sets)
    Function("astronef_take_off", 0x13d04, ("l",), "actions.c", native=True),
    # batch 78: a computer player's landing site drawn, its deployment animated (host only: its sample waits poll
    # sites the splice moves)
    Function("computer_choose_landing", 0x1f096, (), "ai_turn.c", result="w", native=True),
    # batch 79: every astronef of the computer player's taking off (host only, as astronef_take_off)
    Function("computer_take_off", 0x21498, (), "actions.c", native=True),
    # batch 80: a human player's deployment (host only until its waits became scheduled sites; native at batch 153)
    Function("human_deploy", 0x17246, ("w", "w"), "landing.c", native=True),
    # batch 81: the deployment turn, every player in turn (host only at first, as human_deploy was)
    Function("turn_deployment", 0x10480, (), "game.c", native=True),
    # batch 82: a human player's landing site (host only at first; native at batch 153)
    Function("human_choose_landing", 0x16ace, ("w", "l"), "landing.c", result="w", native=True),
    # batch 83: the landing turn, every player in turn (host only at first, as human_choose_landing was)
    Function("turn_landing", 0x102f0, (), "game.c", native=True),
    # batch 84: the turn-21 take-off decision (host only, as ask_take_off)
    Function("turn21_take_off_decision", 0x10fb6, (), "game.c", result="w", native=True),
    # batch 85: BIOS Setexc (the kit's new model) and the swap trap / screens around it
    Function("bios_setexc", 0x278ec, ("w", "l"), "tos.c", result="l", native=True),
    Function("install_swap_trap", 0x26a4e, (), "screen.c", native=True),
    Function("remove_swap_trap", 0x26a68, (), "screen.c", native=True),
    Function("init_screens", 0x264c6, (), "screen.c", native=True),
    Function("free_screens", 0x2652c, (), "screen.c", native=True),
    # batch 86: the end of the game (host only: they hang on target; the run is diffed at the hang)
    Function("halt_reset_computer", 0x25f9e, (), "scores.c", stop=0x25fc4, native=True),
    Function("end_of_game", 0x25e88, (), "scores.c", stop=0x25fc4, native=True),
    # batch 87: an astronef captured (host only, as end_of_game, which ends it when one player is left)
    Function("capture_astronef", 0x13810, ("l", "w", "w"), "combat.c", stop=0x25fc4, native=True),
    # batch 88: the directory search and the keyboard table (the kit's new Fgetdta / Fsfirst / Fsnext / Keytbl)
    Function("gemdos_fgetdta", 0x28c74, (), "tos.c", result="l", native=True),
    Function("gemdos_fsfirst", 0x28c88, ("l", "w"), "tos.c", result="l", native=True),
    Function("gemdos_fsnext", 0x28ca4, (), "tos.c", result="l", native=True),
    Function("list_save_files", 0x1e44a, ("w", "l", "l"), "files.c", result="w", native=True),
    Function("detect_keyboard_layout", 0x11c34, (), "menu.c", native=True),
    # batch 89: the sample player's Timer A handlers, diffed as interrupts (entered through an exception frame; spliced
    # through an interrupt stub, atari/splice/splice.py)
    Function("sample_irq_once", 0x24b02, (), "sound.c", irq=True, native=True),
    Function("sample_irq_repeat", 0x24b5a, (), "sound.c", irq=True, native=True),
    # batch 90: the Timer C handler (an interrupt; it chains to the vector it replaced) and its per-second blink
    Function("blink_turn_marker", 0x25956, (), "game.c", native=True),
    Function("timer_c_handler", 0x1955c, (), "game.c", irq=True, native=True),
    # batch 91: the computer's commands carried out (an astronef capture may end the game: diffed at its hang)
    Function("run_ai_command", 0x1f6e8, ("l",), "ai_script.c", result="l", stop=0x25fc4, native=True),
    Function("ai_run_action", 0x2000c, ("w", "rest"), "ai_script.c", result="w", stop=0x25fc4, native=True),
    # batch 92: the plan executors (host only: a second sound in a run waits for the first, the kit's scheduled stores
    # end those waits, and the spliced C's own spin loops never see them)
    Function("ai_move_unit_to", 0x235c8, ("l", "w", "w", "w", "w"), "ai_tactics.c", native=True),
    Function("ai_move_avoiding_fire", 0x22566, ("l", "l", "w", "w", "w", "w"), "ai_tactics.c", native=True),
    Function("ai_exec_board_astronef", 0x21454, ("l",), "ai_tactics.c", native=True),
    Function("ai_exec_fire", 0x224b6, ("l",), "ai_tactics.c", native=True),
    Function("ai_exec_capture", 0x23550, ("l",), "ai_tactics.c", native=True),
    Function("ai_exec_astronef_capture", 0x239c8, ("l",), "ai_tactics.c", stop=0x25fc4, native=True),
    # batch 93: the AI's single steps (host only where a run makes several, each with its sound: see batch 92)
    Function("ai_step_aside", 0x228cc, ("l",), "ai_tactics.c", result="w", native=True),
    Function("ai_split_mountain_tanks", 0x22818, (), "ai_tactics.c", native=True),
    Function("ai_astronefs_load_ore", 0x214f6, (), "ai_tactics.c", result="w", native=True),
    Function("ai_free_stranded", 0x20acc, (), "ai_tactics.c", native=True),
    # batch 94: the units gathering at the astronefs (the runs that move are host only: their sounds' waits)
    Function("ai_choose_astronef_move", 0x210a4, ("l", "l", "l", "w"), "ai_tactics.c", result="w", native=True),
    Function("ai_return_to_astronefs", 0x20fac, ("w",), "ai_tactics.c", native=True),
    # batch 95: a weather layer's ore errand (host only: its move, load and build sounds wait for each other)
    Function("ai_layer_fetch_and_build", 0x207b6, ("w",), "ai_tactics.c", native=True),
    # batch 96: the carriers' ore hauls (host only: a put-down or a move, each with its sound)
    Function("ai_plan_ore_haul", 0x23cb0, ("l",), "ai_tactics.c", result="l", native=True),
    Function("ai_ore_haul_step", 0x2416e, (), "ai_tactics.c", native=True),
    # batch 97: a computer player's whole turn (host only, as its callees)
    Function("computer_turn", 0x1ecf4, ("w", "w"), "ai_turn.c", native=True),
    # batch 98: the hidden "ROBOT ?" question (host only: its key waits poll sites the splice moves)
    Function("ask_robot_takeover", 0x145f4, (), "combat.c", result="l", native=True),
    # batch 99: the intro (host only: its waits poll sites the splice moves)
    Function("play_intro_sequence", 0x11960, (), "menu.c", native=True),
    # batch 100: the music's Timer A handler, run as an interrupt (as batch 89's)
    Function("music_irq", 0x24bd6, (), "sound.c", irq=True, native=True),
    # batch 101: the TOS trap stubs (host only: every caller is spliced C, which traps through tos_trap.S)
    Function("gemdos_trap", 0x27a10, ("w", "rest"), "tos.c", result="l", splice=False, native=True),
    Function("bios_trap", 0x27a38, ("w", "rest"), "tos.c", result="l", splice=False, native=True),
    Function("xbios_trap", 0x27a60, ("w", "rest"), "tos.c", result="l", splice=False, native=True),
    # batch 102: the GEMDOS bindings no code calls, on declared calls (kit os.h, "DECLARED CALLS")
    Function("gemdos_fattrib", 0x27994, ("l", "w", "w"), "tos.c", result="l", native=True),
    Function("gemdos_fdup", 0x279b6, ("w",), "tos.c", result="l", native=True),
    Function("gemdos_fforce", 0x279ce, ("w", "w"), "tos.c", result="l", native=True),
    Function("gemdos_frename", 0x279ea, ("w", "l", "w"), "tos.c", result="l", native=True),
    # batch 103: the XBIOS bindings Initmous and Xbtimer, on declared calls
    Function("xbios_initmous", 0x277a6, ("w", "l", "l"), "tos.c", result="l", native=True),
    Function("xbios_xbtimer", 0x27934, ("w", "w", "w", "l"), "tos.c", result="l", native=True),
    # batch 104: the floppy bindings Floprd, Flopwr, Flopfmt, on declared calls
    Function("xbios_floprd", 0x28b0a, ("l", "l", "w", "w", "w", "w", "w"), "tos.c", result="l", native=True),
    Function("xbios_flopwr", 0x28b3c, ("l", "l", "w", "w", "w", "w", "w"), "tos.c", result="l", native=True),
    Function("xbios_flopfmt", 0x28b6e, ("l", "l", "w", "w", "w", "w", "w", "l", "w"), "tos.c", result="l", native=True),
    # batch 105: the keyboard layout parked in the TRAP #6 vector for EMBLEMES.TOS
    Function("set_trap6_vector", 0x11c1c, (), "menu.c", result="l", native=True),
    # batch 106: register glue -- a4 set to the small-data base, a byte sent to the IKBD (host only: register glue)
    Function("crt0_set_a4", 0x28cf8, ("l",), "crt0.c", splice=False, regs=("a4",), outs=("a4",), native=True),
    Function("ikbd_send_byte", 0x26868, ("l",), "ikbd.c", splice=False, regs=("d1",), native=True),
    # batch 107: the IKBD driver's supervisor install / remove routines (spliced from batch 108: mask_interrupts)
    Function("ikbd_reset_install_sv", 0x2671a, (), "ikbd.c", native=True),
    Function("ikbd_mode0_install_sv", 0x2672e, (), "ikbd.c", native=True),
    Function("ikbd_remove_sv", 0x2683c, (), "ikbd.c", native=True),
    # batch 108: their Supexec wrappers, the driver's mode set first
    Function("ikbd_install_mode0", 0x266a2, (), "ikbd.c", native=True),
    Function("ikbd_install_mode2", 0x266c2, (), "ikbd.c", native=True),
    Function("ikbd_install_mode3", 0x266e2, (), "ikbd.c", native=True),
    Function("ikbd_remove", 0x26702, (), "ikbd.c", native=True),
    # batch 110: the Timer C shim, run as an interrupt (as the other handlers)
    Function("timer_c_etv_shim", 0x2649e, (), "platform.c", irq=True, native=True),
    # batch 111: the ACIA interrupt and its byte reader (host only: the interrupt path, as the other handlers)
    Function("acia_interrupt", 0x26880, (), "ikbd.c", irq=True, native=True),
    Function("ikbd_read_byte", 0x268aa, (), "ikbd.c", native=True),
    # batch 112: the file selector (host only, as input_text_field: its waits poll through the scheduled-write model)
    Function("file_selector", 0x1e55e, ("w", "w", "l", "w", "l", "l", "w", "l"), "files.c", result="l", native=True),
    # batch 113: the two dialogs over the file selector (host only, as file_selector)
    Function("save_or_load_dialog", 0x1d39a, ("w",), "disk.c", result="w", native=True),
    Function("choose_emblem_file", 0x1e28a, (), "files.c", result="w", native=True),
    # batch 109 (fdc_wait_done), batch 114 (the copy protection and its FDC glue) and batch 51's fdc_delay: removed
    # 2026-12-06 with the copy protection (STATUS.md, "Copy protection removed")
    # batch 115: the disk swaps, on the kit's declared-absent files (host only: they wait in wait_for_press, whose site
    # the splice moves)
    Function("prompt_save_disk", 0x1d274, (), "dialogs.c", native=True),
    Function("save_game_dialog", 0x1d328, (), "disk.c", native=True),
    # batch 116: the emblem editor as a child program, on the kit's declared Pexec (mode 0 only)
    Function("run_emblemes", 0x1192a, (), "menu.c", result="l", native=True),
    # batch 117: the main menu; a case ends in the game it starts, at game_main's entry (its own stop, batch 123). Host
    # only: its waits poll sites the splice moves
    Function("main_menu", 0x1165a, (), "menu.c", native=True),
    # batch 118: the human player's turn on the board. x / y are the original's d4 / d5, kept across passes (a first
    # pass that skips the click reads them as play_turn left them). Spliced through register stubs
    Function("human_turn_loop", 0x11c72, ("w", "w"), "turn.c", regs=("d4", "d5"), native=True),
    Function("human_turn", 0x108dc, ("w", "w", "w"), "turn.c", regs=(None, "d4", "d5"), native=True),
    Function("play_turn", 0x105e2, ("w",), "turn.c", native=True),
    Function("player_setup_screen", 0x1d81e, (), "setup.c", native=True),
    # batch 122: the game; it never returns (end_of_game halts at 0x25fc4), so a new game stops at its own turn_landing
    Function("game_main", 0x10a6e, (), "game.c", stop=0x25fc4, native=True),
    # batch 123: the game's record, then the game (its cases stop at game_main's entry)
    Function("start_game", 0x101be, (), "game.c", stop=0x25fc4, native=True),
    # batch 124: the program's main; its cases stop at main_menu's entry. C cannot name a function `main`: fmp_main
    Function("main", 0x1013a, (), "game.c", stop=0x25fc4, symbol="fmp_main", native=True),
    # batch 125: the start-up, both stopped at main's entry (a case's own stop); `_start` is a host start-up name
    Function("crt0", 0x28cb8, ("l",), "crt0.c", stop=0x25fc4, native=True),
    Function("_start", 0x10000, ("l",), "crt0.c", stop=0x25fc4, symbol="program_start", native=True),
)

BY_NAME = {f.name: f for f in FUNCTIONS}
