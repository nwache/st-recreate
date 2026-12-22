/* pen_number (src/text.c) with emit_decimal_digit, cut out by atari/release/test_fixes_host.py and called through
 * call_pen_number (the test's wrapper: pen_number is static). digit_buffer is linked one byte into `area`
 * (--defsym), so the byte before it is ours to watch; pen_string's stub prints what would be drawn.
 *
 * Prints, for each value and digit count: "<value>/<power>: [<drawn>] before <byte before the buffer>". 20800 with
 * power 100 is the original's NUL first digit (20800 / 100 = 208, and '0' + 208 wraps to 0), which wrote a '0' before
 * the buffer (bug 8); 1234 with power 100 drew ':' + "34", the character after '9'. */
#include <stdint.h>
#include <stdio.h>
#include "machine.h"
#include "text.h"

#define AREA_BYTES (1 + DIGIT_BUFFER_BYTES)
#define SENTINEL   '#'

char area[AREA_BYTES];

struct pen;
void call_pen_number(uint32_t value, uint32_t power);

void pen_string(struct pen *pen, const char *text)
{
    (void)pen;
    printf("[%s]", text);
}

static void show(uint32_t value, uint32_t power)
{
    area[0] = SENTINEL;
    printf("%lu/%lu: ", (unsigned long)value, (unsigned long)power);
    call_pen_number(value, power);
    printf(" before %c\n", area[0] ? area[0] : '0' - 1);
}

int main(void)
{
    show(42, WORD3_FIRST_POWER);
    show(0, WORD3_FIRST_POWER);
    show(1234, WORD3_FIRST_POWER);
    show(20800, WORD3_FIRST_POWER);
    show(65535, WORD5_FIRST_POWER);
    show(4000000000u, LONG6_FIRST_POWER);
    return 0;
}
