/* hw.c — the candidate side of the seeded hardware read model. WHY it exists and what it must agree
 * with is in ../include/hw.h and TRAP_MODEL.md ("Phase 7"); the contract the harness reads it
 * through is in ../README.md, "What the candidate .so must export".
 *
 * It lives in the kit, beside src/psg.c and the refusal tally, because the contract is kit-wide and
 * kit.mk sweeps every kit source into every project's candidate — so both surfaces are one
 * implementation shared by every game rather than a copy per project.
 *
 * The two surfaces mirror the oracle's (oracle/shim.c) deliberately: the LEDGER is the ordered
 * (slot, value) read stream, which is what catches a read that is missing, extra, out of order or
 * aimed at the wrong modeled address; the FILE is what those reads are served from, compared as a
 * cross-check that the two model implementations have not drifted. Neither is in the image, so
 * neither is covered by the byte diff — that is exactly why both are exported and compared.
 *
 * ON-TARGET builds do not compile this file: a reconstruction running on real hardware reads the
 * address itself. Off target it IS compiled, into every candidate by kit.mk. One that did compile
 * it on target would also need OS_NO_REFUSAL_TALLY, since hw_read8 routes a refusal through
 * os_refused(). (The first clause read "Off-target" until batch 42 phase A, which contradicted the
 * rest of the sentence and the build it describes.)
 */
#include <stdint.h>

#include "os.h"
#include "hw.h"

static uint8_t  g_hw_bytes[OS_HW_NSLOTS];   /* the declared bytes a read is served from */
static uint32_t g_hw_bytes_known;           /* bit S = slot S's contents were declared */
static os_hw_seq_t g_hw_seq;                /* the declared SEQUENCES (os.h, "DECLARED SEQUENCES"), as shim.c's */
/* The ordered read stream. Two parallel arrays rather than an array of structs so the harness can
 * cast each one straight through ctypes, the way it already does the oracle's. */
static uint8_t  g_hw_slot[OS_HW_LOG_MAX];
static uint8_t  g_hw_val[OS_HW_LOG_MAX];
static uint32_t g_hw_n;
/* ...and the WRITE ledger's, whose surfaces are at the bottom of this file. Its LENGTH is declared
 * here because `g_hw_reset` clears it: one reset per candidate run, not two, so a run cannot be
 * given a fresh read stream and the previous run's stores. */
static uint32_t g_hw_write_addr[OS_HW_WRITE_LOG_MAX];
static uint8_t  g_hw_write_width[OS_HW_WRITE_LOG_MAX];
static uint32_t g_hw_write_val[OS_HW_WRITE_LOG_MAX];
static uint32_t g_hw_write_n;

/* Clear the ledger and install the run's seed — the bytes the case declares the machine held on
 * entry. The harness calls this before EACH candidate run, the poison re-run included, so a run
 * always starts from the case's own state and never from the previous run's, exactly as the oracle's
 * file is re-seeded per osh_run. `seed` is read only where `known` declares a slot, so a caller with
 * nothing to declare may pass NULL. */
void g_hw_reset(const uint8_t *seed, uint32_t known) {
    g_hw_n = 0;
    g_hw_write_n = 0;      /* the WRITE ledger is this run's stores only; see hw_log_write below */
    /* The install is os.h's, shared verbatim with shim.c's hw_enter_run, so the two implementations
     * cannot hold two different ideas of what an undeclared ACIA status reads. */
    g_hw_bytes_known = os_hw_install_seed(g_hw_bytes, seed, known);
    os_hw_seq_install(&g_hw_seq, NULL, NULL);   /* no sequences until g_hw_seq_reset installs the case's */
}

/* Install the run's declared sequences (os.h, "DECLARED SEQUENCES"), after g_hw_reset: the harness calls both before
 * each candidate run, as emu.run hands the oracle the same pair. NULLs declare none. */
void g_hw_seq_reset(const uint8_t *vals, const uint8_t *lens) {
    g_hw_bytes_known |= os_hw_seq_install(&g_hw_seq, vals, lens);
}

uint32_t        g_hw_log_count(void)  { return g_hw_n; }
const uint8_t  *g_hw_log_slots(void)  { return g_hw_slot; }
const uint8_t  *g_hw_log_vals(void)   { return g_hw_val; }
const uint8_t  *g_hw_file(void)       { return g_hw_bytes; }
uint32_t        g_hw_file_known(void) { return g_hw_bytes_known; }

/* Append one read. Entries past the cap are dropped exactly as the oracle's ledger drops them, so a
 * run longer than the cap still compares like for like; the harness refuses a comparison at the cap
 * rather than trust a truncated one. */
static void hw_log(int slot, uint8_t value) {
    if (g_hw_n >= OS_HW_LOG_MAX)
        return;
    g_hw_slot[g_hw_n] = (uint8_t)slot;
    g_hw_val[g_hw_n] = value;
    g_hw_n++;
}

/* The project's opt-in slot groups (os.h, OS_HW_OPTIN_MFP), installed once per process by the harness from
 * project.toml, as emu.py installs the oracle's: off, an opt-in address is refused like any unmodeled one. */
static uint32_t g_hw_optin_slots;
void g_hw_optin(uint32_t mask) { g_hw_optin_slots = mask & ~OS_HW_ALWAYS_SLOTS; }
/* ...and those whose BYTE stores the model keeps (`hw_mfp_write_through`), as shim.c's g_hw_write_through */
static uint32_t g_hw_write_through_slots;
void g_hw_write_through(uint32_t mask) { g_hw_write_through_slots = mask & OS_HW_OPTIN_MFP; }

uint8_t hw_read8(uint32_t addr) {
    int slot = os_hw_slot_enabled(addr, g_hw_optin_slots);
    /* An address the model does not name is refused WITHOUT a ledger entry: the oracle has no entry
     * for it either (its callback answers such an address 0 and records nothing), so logging one
     * here would diverge the streams for a reason that is not about this read. */
    if (slot < 0)
        return (uint8_t)os_refused(0);
    /* A declared byte is served; an undeclared one is refused — and the event is logged EITHER WAY,
     * because a refused read still HAPPENED and the oracle logs its own (see shim.c's hw_read). */
    uint8_t served;
    if (g_hw_seq.mask & (1u << slot)) {          /* a sequence: the next byte; past its end, refused as the oracle */
        if (os_hw_seq_next(&g_hw_seq, slot, &served))
            g_hw_bytes[slot] = served;
        else
            served = (uint8_t)os_refused(0);
    } else {
        served = (g_hw_bytes_known & (1u << slot))
                 ? g_hw_bytes[slot]
                 : (uint8_t)os_refused(0);       /* see hw.h: an undeclared byte is an input */
    }
    hw_log(slot, served);
    return served;
}

/* A WORD read: only of the word-readable pair (os.h's os_hw_word_slot), served as the oracle serves `move.w`
 * there -- two byte reads, high then low. Any other address is refused unledgered, as the oracle's wide read of a
 * modeled byte is refused. */
uint16_t hw_read16(uint32_t addr) {
    if (os_hw_word_slot(addr, g_hw_optin_slots) < 0)
        return (uint16_t)os_refused(0);
    uint16_t high = hw_read8(addr);
    return (uint16_t)(high << 8 | hw_read8(addr + 1));
}


/* ================================================================================================
 * THE HARDWARE WRITE MODEL (TRAP_MODEL.md, "Phase 10"). What it is for and what it pins are in
 * ../include/hw.h; this is the ledger behind it, and it mirrors shim.c's g_hw_write_* exactly.
 * Its arrays are declared at the top of this file, with g_hw_reset, which is the ONE reset both
 * ledgers get.
 * ============================================================================================= */
uint32_t        g_hw_write_count(void)   { return g_hw_write_n; }
const uint32_t *g_hw_write_addrs(void)   { return g_hw_write_addr; }
const uint8_t  *g_hw_write_widths(void)  { return g_hw_write_width; }
const uint32_t *g_hw_write_vals(void)    { return g_hw_write_val; }

static void hw_log_write(uint32_t addr, uint32_t width, uint32_t value) {
    /* Only one of the three DECODED I/O blocks belongs here, and anything else is a REFUSAL rather
     * than an entry — hw.h lists both shapes this rejects and why neither can be a ledger entry.
     * The test is deliberately unmasked, so the untranslated `$ffff8240` is refused too rather than
     * silently equated with `$ff8240`: os_hw_is_io's own header has that argument. Note this covers
     * an IMAGE address by construction, since every block starts far above OS_IMAGE_SIZE. */
    if (!os_hw_is_io(addr)) {
        os_refused(0);
        return;
    }
    if (width == OS_HW_WRITE_WIDTH_8) {             /* a write-through slot keeps a byte store, as the oracle does */
        int slot = os_hw_slot_enabled(addr, g_hw_optin_slots);
        if (slot >= 0 && (g_hw_write_through_slots & (g_hw_optin_slots & (1u << slot)))) {
            g_hw_bytes[slot] = (uint8_t)value;
            g_hw_bytes_known |= 1u << slot;
        }
    }
    /* Entries past the cap are dropped exactly as the oracle's are, so a run longer than the cap
     * still compares like for like; the harness refuses a comparison at the cap rather than trust a
     * truncated one. */
    if (g_hw_write_n >= OS_HW_WRITE_LOG_MAX)
        return;
    g_hw_write_addr[g_hw_write_n] = addr;
    g_hw_write_width[g_hw_write_n] = (uint8_t)width;
    g_hw_write_val[g_hw_write_n] = value & os_hw_write_mask(width);
    g_hw_write_n++;
}

void hw_write8(uint32_t addr, uint32_t value)  { hw_log_write(addr, OS_HW_WRITE_WIDTH_8, value); }
void hw_write16(uint32_t addr, uint32_t value) { hw_log_write(addr, OS_HW_WRITE_WIDTH_16, value); }
void hw_write32(uint32_t addr, uint32_t value) { hw_log_write(addr, OS_HW_WRITE_WIDTH_32, value); }

/* The three READ-MODIFY-WRITE operations, off target. ../include/hw.h has the whole contract; the
 * one line that matters here is that the read half these stand for is of an address the seeded READ
 * model does not name, and the ORACLE'S read of such an address answers a fabricated 0 — so the
 * byte the oracle's own `bset`/`bclr`/`andi.b` computes and ledgers is `0 | bit`, `0 & ~bit` and
 * `0 & mask`. These reproduce exactly that, which is why introducing them changed no ledger
 * comparison. A build for the real Atari does not compile this file and supplies each as the
 * genuine instruction on the register, where the read half is the byte the chip really holds. */
#define HW_RMW_FABRICATED_READ 0u   /* the byte the oracle serves for an unmodeled register */

/* The read half of a read-modify-write: on a MODELED (and enabled) register the oracle's instruction reads it
 * through the seeded model -- served the case's byte and ledgered -- so this does the same; on any other the
 * fabricated 0 above. (No project read-modify-writes an always-on slot; the opt-in MFP group is what puts such a
 * register in the model.) */
static uint8_t hw_rmw_read(uint32_t addr) {
    return os_hw_slot_enabled(addr, g_hw_optin_slots) >= 0 ? hw_read8(addr) : HW_RMW_FABRICATED_READ;
}

void hw_bset8(uint32_t addr, uint32_t bit) {
    hw_log_write(addr, OS_HW_WRITE_WIDTH_8, hw_rmw_read(addr) | (1u << bit));
}

void hw_bclr8(uint32_t addr, uint32_t bit) {
    hw_log_write(addr, OS_HW_WRITE_WIDTH_8, hw_rmw_read(addr) & ~(1u << bit));
}

void hw_and8(uint32_t addr, uint32_t mask) {
    hw_log_write(addr, OS_HW_WRITE_WIDTH_8, hw_rmw_read(addr) & mask);
}
