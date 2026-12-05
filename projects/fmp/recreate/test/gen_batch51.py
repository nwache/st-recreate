"""Case generators for batch 51: register glue with several result registers (catalog `outs`)."""
from recreate_kit.batch.cases import case


@case("colour_to_plane_masks", count=40)
def colour_to_plane_masks(rng, shift):
    """every colour 0-15, and junk above the low four bits"""
    while True:
        yield [rng.choice((rng.randrange(16), rng.randrange(1 << 32)))], {}


@case("fdc_delay", count=2)
def fdc_delay(rng, shift):
    while True:
        yield [], {}
