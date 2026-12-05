"""Case generators for src/menu.c (test/cases.py protocol)."""
from recreate_kit.batch.cases import case

MAIN_MENU_BUTTONS = 0x28eae          # inside the program: moves with `shift`


@case("find_rect_at", count=80, poison=False)
def find_rect_at(rng, shift):
    for x, y in ((0, 0), (100, 50), (160, 100), (200, 150), (-5, 300), (319, 199)):
        yield [x, y, MAIN_MENU_BUTTONS + shift], {}
    while True:
        yield [rng.randrange(-50, 400), rng.randrange(-50, 300), MAIN_MENU_BUTTONS + shift], {}
