"""Case generators for batch 108: the IKBD driver's Supexec wrappers -- ikbd_install_mode0 / 2 / 3 set the driver's
mode word and run their install routine through XBIOS Supexec (the kit's oracle runs it nested, the C runs its C:
batch 107's routines), ikbd_remove runs the removal. Batch 107's scene, the mode word random on entry.
"""
from recreate_kit.batch.cases import case
from gen_batch107 import IKBD_VBL, _scene
from world import word

IKBD_MODE = 0x2a192


def _wrapper(name, special=0):
    @case(name, count=12)
    def generator(rng, shift):
        for n in range(1 << 30):
            pokes = _scene(rng, shift, special + shift if special else 0, n)
            pokes[IKBD_MODE + shift] = word(rng.choice((0, 2, 3, rng.randrange(1 << 16))))
            yield [], pokes
    return generator


for _name in ("ikbd_install_mode0", "ikbd_install_mode2", "ikbd_install_mode3"):
    _wrapper(_name)
_wrapper("ikbd_remove", IKBD_VBL)
