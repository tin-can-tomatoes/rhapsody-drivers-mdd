# rhapsody-drivers-mdd

Drivers for Rhapsody 5.6 (Mac OS X Server 1.2v3) on the Power Mac G4 MDD
(PowerMac3,6), for hardware that Rhapsody's own drivers do not support. Each
driver has its own directory with its source, its tools and a README that
explains how to install, use and rebuild it.

| Driver | Directory | Hardware | Status |
|---|---|---|---|
| PPCSnapper 0.1 (sound) | [`PPCSnapper/`](PPCSnapper/) | TAS3004 ("snapper") codec, output only (44.1 kHz, 16-bit, stereo) | Reported working on the owner's MDD: internal speaker, volume from the Sound preferences, loading at boot, and installing from the package on a clean installation, including through the graphical Installer on a system freshly installed from the patched installer disc, with sound working after a restart. The keyboard's volume keys do not work. Headphones and line-out untested. |

## Getting the drivers

The drivers are built inside Rhapsody with Apple's Mac OS X Server 1.0
developer tools, which most users will not have, so the built drivers are
attached to this repository's releases rather than kept in the source tree.
For PPCSnapper the release holds the driver bundle, the tools, an Installer
package and a shell installer; see `PPCSnapper/README.md`.

## Related repositories

Getting Rhapsody to start and run on the MDD in the first place (boot loader,
kernel and display patches) is the job of the patchers:

- [rhapsody-patcher-mdd-macos9](https://github.com/tin-can-tomatoes/rhapsody-patcher-mdd-macos9):
  Mac OS 9 app that patches a disk holding an installed Rhapsody system;
- [rhapsody-patcher-mdd-linux](https://github.com/tin-can-tomatoes/rhapsody-patcher-mdd-linux):
  the same patches from Linux, and an MDD-ready installer disc image;
- [rhapsody-patcher-common](https://github.com/tin-can-tomatoes/rhapsody-patcher-common):
  the patch logic both share.

QEMU drivers live in rhapsody-drivers-qemu.

Copyright (c) 2026 tomatoes. This program is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as published
by the Free Software Foundation; either version 2 of the License, or (at your
option) any later version. It is distributed without any warranty; see
[LICENSE](LICENSE). The KeyWest I2C write routine in PPCSnapper's
`snapper_hw.c` is adapted from the Linux kernel's
`arch/powerpc/platforms/powermac/low_i2c.c`, copyright (C) 2003-2005 Ben.
Herrenschmidt, which is why this repository is under the GPL.
