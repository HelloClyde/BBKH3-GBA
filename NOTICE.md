# Source and license notices

The H3 frontend derives from HelloClyde/BBKH2-GBA revision
1665446abb6e67b825b98319bf0ae6696161824c. It replaces the platform layer,
selector, screen presentation and input with H3 implementations. The H3 port
uses GPL-3.0-or-later under the same terms as that frontend.

This H2 port derives from HelloClyde/BBKH1-GBA at
3d2b6d4d047e33fb68a72b61d3da13ec8444e427. The H1 and H2 platform, frontend, runtime, build scripts, homebrew tests and original
icon are released under GNU GPL version 3 or (at your option) any later version.
See LICENSE. Copyright (C) 2026 HelloClyde and contributors.

`src/libc/freestanding.c` and the initial freestanding declarations were adapted
from this author's HelloClyde/BBK9588-gba, commit
`57c2792ec374b394df24c0ee898bb8624cf95a85`. The H1 adaptation is distributed under
the H1 project's GPL-3.0-or-later terms. It replaces 9588 firmware dependencies
with H1 calls, now adapted to the H2 API. This does not change the license of the separate 9588 repository.

Third-party components retain their upstream terms and copyright notices:

- `third_party/gpsp`: libretro/gpSP at
  `69e86ebe89f14c3f5f75b809c12c0a953b3d6ce4`, GPL-2.0-or-later as stated in
  the compiled source headers. Includes libretro-common components under their
  individual notices. The open GBA BIOS is by Normmatt and the VBA/VBA-M teams;
  its source headers also allow GPL-2.0-or-later. BIOS source is included in the
  pinned checkout and full source bundle.
- `third_party/gnuboy`: rofl0r/gnuboy at
  `c367bb4ba96fb07cd62f72f5ecb43aeff7012564`, GPL-2.0-or-later as stated in
  `main.c`'s copyright text. Retain its COPYING and CREDITS.
- The Apache-2.0 licensed [BBKH3-SDK](https://github.com/HelloClyde/BBKH3-SDK) at
  `89f797e1350f5f4c9fd01f01afbbf859acce9504` (vendor/h3-sdk) supplies the H3 startup, application services
  and package builder. H2 SDK objects are not linked. GUIOS supplies fonts
  at runtime. No firmware or device font is included.
- The combined GameBoy application uses GPL-3.0-or-later, selecting GPLv3
  under the upstream cores' later-version options.
- GNU MIPS toolchain binaries are build dependencies, not bundled with the
  application. Their GPL and runtime-library exception terms remain upstream;
  GCC 15.2.0 sources: https://ftp.gnu.org/gnu/gcc/gcc-15.2.0/ .

Port-specific modifications to gpSP and gnuboy are reproduced in build copies by
`tools/prepare_gpsp.py` and `tools/prepare_gnuboy.py`, retaining upstream headers.
The gpSP and gnuboy checkouts stay at their pinned upstream versions.

`assets/gba-icon.png` was generated for this project using imagegen. The original
handheld composition follows the glossy visual style of H1 applications; no
existing application's icon pixels were reused. See `assets/README.md`.

No firmware, device dumps, commercial ROMs or Nintendo BIOS are supplied.
