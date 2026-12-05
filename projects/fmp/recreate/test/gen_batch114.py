"""Case generators for batch 114: the copy protection and its FDC glue, under the kit's DMA/FDC hardware group.

The glue reads the DMA chip once per register a call (fdc_read_sector_ids the address counter's three bytes,
fdc_force_interrupt the FDC's status word), each declared one byte. The protection's body reads them once per
sector it tries -- up to 3 tries for sector 0, then 66 sectors -- so its case declares each register a SEQUENCE, one
byte per read, built from a Python model of the body's two loops (`_plan`): a sector "reads" when its status has the
CRC error bit and not record-not-found and the counter ends at the buffer's end. The DMA's own memory writes are not
modeled, so the case seeds the sector buffer (header, signature copies, or a corruption) and every read sees it.
The FDC's interrupt line (GPIP bit 5) is declared low: each wait ends at its first poll.
"""
import itertools

from recreate_kit.batch.cases import HW_SEED, PSG_SEED, case

FDC_DATA, FDC_DATA_LO, GPIP = 0xff8604, 0xff8605, 0xfffa01
DMA_ADDR = (0xff8609, 0xff860b, 0xff860d)       # high, mid, low
GPIP_FDC_IRQ = 0x20
PSG_PORT_A = 14
CRC_ERROR, RECORD_NOT_FOUND = 0x08, 0x10
HEADER, SIGNATURE, BUFFER, SECTOR_BYTES = 0x260ac, 0x260c4, 0x260dc, 0x200
HEADER_BYTES = b"STARTER."                       # the program's bytes at HEADER, and SIGNATURE's first 8
SIGNATURE_BYTES = HEADER_BYTES + bytes(range(0xf0, 0x100))
COPIES = (0, 0x54, 0xa8)                         # where a signed sector carries the signature
HEADER_ATTEMPTS, SIGNED_SECTORS, NEEDED = 3, 0x42, 0x3c


def _gpip(rng):
    """GPIP with the FDC's interrupt line low (the command done), its other bits anything"""
    return rng.randrange(0x100) & ~GPIP_FDC_IRQ


@case("fdc_read_sector_ids", count=30, max_insns=200_000)
def fdc_read_sector_ids(rng, shift):
    while True:
        counter = [rng.randrange(0x100) for _ in DMA_ADDR]
        pokes = {HW_SEED: {GPIP: _gpip(rng), **dict(zip(DMA_ADDR, counter))}}
        yield [FDC_DATA, rng.randrange(1 << 32), rng.randrange(0, 0x10000)], pokes


@case("fdc_force_interrupt", count=20, max_insns=100_000)
def fdc_force_interrupt(rng, shift):
    while True:
        pokes = {HW_SEED: {FDC_DATA: rng.randrange(0x100), FDC_DATA_LO: rng.randrange(0x100)}}
        yield [FDC_DATA, rng.randrange(1 << 32)], pokes


def _reading(rng, good, end):
    """one sector's (status, counter): a read the body counts when `good`, else one of the ways it fails"""
    if good:
        return CRC_ERROR | rng.choice((0, 0x01, 0x20, 0x80, 0xa1)), end
    way = rng.choice(("no crc error", "not found", "short", "both"))
    status = {"no crc error": rng.choice((0, 0x01, 0x20)), "not found": RECORD_NOT_FOUND | CRC_ERROR,
              "short": CRC_ERROR, "both": RECORD_NOT_FOUND}[way]
    counter = end - rng.choice((2, 0x200, 0x10000)) if way == "short" else end
    return status, counter & 0xffffff


def _buffer(rng, header_ok, corrupt_copy):
    """the sector the DMA would have read: the signature at its three offsets (copy `corrupt_copy` corrupted, when not
    None), the header in front (or corrupted), noise between"""
    data = bytearray(rng.randrange(0x100) for _ in range(SECTOR_BYTES))
    for at in COPIES:
        data[at:at + len(SIGNATURE_BYTES)] = SIGNATURE_BYTES
    if corrupt_copy is not None:     # past the header (which _plan decides): every copy's longs 2..5
        at = COPIES[corrupt_copy] + rng.randrange(len(HEADER_BYTES), len(SIGNATURE_BYTES))
        data[at] ^= 1 << rng.randrange(8)
    if not header_ok:
        data[rng.randrange(len(HEADER_BYTES))] ^= 1 << rng.randrange(8)
    return bytes(data)


def _plan(rng, end, header_ok, enough=False):
    """the (status, counter) of every sector read the body makes: sector 0 until it reads with the header (3 tries),
    then, if it did, sectors 1..0x42 with a good-read count around the 0x3c the check needs (at least it, when
    `enough`: a corrupt signature copy is then what fails the check)"""
    reads = []
    for _ in range(HEADER_ATTEMPTS):
        good = rng.random() < 0.5
        reads.append(_reading(rng, good, end))
        if good and header_ok:
            break
    else:
        return reads
    target = rng.choice((NEEDED, NEEDED + 1, SIGNED_SECTORS) if enough else
                        (NEEDED - 1, NEEDED, NEEDED + 1, SIGNED_SECTORS, 0, rng.randrange(SIGNED_SECTORS + 1)))
    good = set(rng.sample(range(SIGNED_SECTORS), target))
    return reads + [_reading(rng, sector in good, end) for sector in range(SIGNED_SECTORS)]


def _protection(rng, shift):
    for number in itertools.count():
        end = (BUFFER + shift + SECTOR_BYTES) & 0xffffff
        header_ok = rng.random() < 0.8
        corrupt_copy = number // 4 % len(COPIES) if number % 4 == 3 else None   # every fourth case, each copy in turn
        reads = _plan(rng, end, header_ok, enough=corrupt_copy is not None)
        track = rng.randrange(0x10000)
        status_words = [track] + [status for status, _ in reads]   # $ff8604: the track first, then each status
        seed = {GPIP: _gpip(rng), FDC_DATA: [word >> 8 for word in status_words],
                FDC_DATA_LO: [word & 0xff for word in status_words]}
        for index, addr in enumerate(DMA_ADDR):
            seed[addr] = [counter >> (16 - 8 * index) & 0xff for _, counter in reads]
        pokes = {HW_SEED: seed, PSG_SEED: {PSG_PORT_A: rng.randrange(0x100)},
                 BUFFER + shift: _buffer(rng, header_ok, corrupt_copy)}
        yield [], pokes


@case("copy_protection_check_body", count=40, max_insns=4_000_000)
def copy_protection_check_body(rng, shift):
    yield from _protection(rng, shift)


@case("copy_protection_check_sv", count=10, max_insns=4_000_000)
def copy_protection_check_sv(rng, shift):
    yield from _protection(rng, shift)
