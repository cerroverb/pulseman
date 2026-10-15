# md-runtime

A small, permissively licensed, modular Mega Drive / Genesis hardware runtime in C11: the VDP
(state machine and renderer), PSG, YM2612 interface, controller ports and save RAM, with an
SDL2 platform layer for Linux and a WebAssembly build for the browser. It is the runtime for
games reimplemented in C, first the NHL '94 port in the sibling `nhl95` repository, and is
meant to be reused by later ports and other projects.

No 68k or Z80 emulation: the game logic is C, and the game's own sound relay drives the sound
chips directly.

## Status

- WP0 skeleton: done.
- WP1 VDP state machine: done. All eight NHL '94 traces (787 frames: boot, title, menus,
  faceoff, play, pause) replay with registers, VRAM, CRAM and VSRAM byte-exact at every frame and
  every data port read matching the oracle; 89 hand-written unit checks.
- WP2 renderer: pixel-exact on all 786 traced frames; unit tests, the framediff tool and a
  second program's trace still to do.

`make check` (GCC, sanitizers); `CC=clang make MODE=release check` for Clang. Vectors come from
`$MDRT_VECTORS` (default `../nhl95/out/vectors`, recorded with
`../nhl95/tools/oracle/vdptrace.py`).
