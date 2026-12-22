/* hex_step_on_board (src/hex.c) over the whole board, cut out by atari/release/test_fixes_host.py with hex_on_board
 * and the game's step table. Prints one line per hex and direction, "col row dir answer", directions -1..6 (the two
 * outside 0..5 must be refused). */
#include <stdint.h>
#include <stdio.h>
#include "machine.h"
#include "world_state.h"
#include "hex.h"

int main(void)
{
    for (int16_t col = 0; col < BOARD_COLS; col++)
        for (int16_t row = 0; row < BOARD_ROWS; row++)
            for (int16_t dir = -1; dir <= HEX_DIRECTIONS; dir++)
                printf("%d %d %d %u\n", col, row, dir, (unsigned)(hex_step_on_board(col, row, dir) != 0));
    return 0;
}
