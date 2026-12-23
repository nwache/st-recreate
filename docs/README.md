# Docs

Start with **[workflow.md](workflow.md)**: the four phases from a disk image to C that rebuilds the game, and
the batch loop the reconstruction runs on. Then the doc for the task at hand.

## The process

| Doc | Read it to… |
|---|---|
| [workflow](workflow.md) | follow the pipeline: extract, map with Ghidra, rebuild batch by batch, splice and run on target |
| [generators](generators.md) | write a batch's case generator that reaches every branch from the game's own data |
| [gotchas](gotchas.md) | avoid what has already gone wrong: stale builds, alignment, harness refusals, names.txt traps |
| [ghidra-pipeline](ghidra-pipeline.md) | run the headless import and the naming loop; small-model C (a4); Line-A; Ghidra gotchas |
| [ghidra-gui](ghidra-gui.md) | explore in the GUI and bring names back to names.txt |
| [methodology](methodology.md) | choose names: anchors outward, verify from the body, the dead-code hunt |
| [`../tools/recreate_kit/README.md`](../tools/recreate_kit/README.md) | the differential harness: binding a game, the TOS model, the batch loop's commands |
| [`../tools/recreate_kit/TRAP_MODEL.md`](../tools/recreate_kit/TRAP_MODEL.md) | what the oracle models of TOS and the hardware, and what it refuses |

## Atari ST reference

| Doc | Read it to… |
|---|---|
| [binary-formats](binary-formats.md) | parse a `.PRG`/`.TOS` (header, relocations), read disk images, write a `.PRG` or a bootable `.ST` back |
| [m68k-disassembly](m68k-disassembly.md) | read 68000 code: instruction lengths, desyncs, jump tables, indexed addressing |
| [tos-os-calls](tos-os-calls.md) | identify GEMDOS/BIOS/XBIOS/Line-A calls, the basepage, the cookie jar |
| [hardware-map](hardware-map.md) | decode direct hardware access: video, YM2149, MFP, IKBD, STE sound |
| [graphics](graphics.md) | decode planar bitmaps, palettes, sprites (`tools/st_pixels.py`) |
| [sound](sound.md) | find and read a YM2149 driver; samples; the STE mixer |
| [on-target-execution](on-target-execution.md) | build and run the reconstruction on the ST: seams, the bug classes the harness cannot see |

Packed and encrypted executables must be unpacked before the pipeline starts; this repository holds no unpacker
(`binary-formats.md`, "Expect packed files").

The games these docs cite besides Full Metal Planète (Buggy Boy, Joust, Wonder Boy, Bubble Ghost, Zynaps, BLACK ICE,
Flying Shark) are where a rule was first measured, in earlier work that is not part of this repository.
