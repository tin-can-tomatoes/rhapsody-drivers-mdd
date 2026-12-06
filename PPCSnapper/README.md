# PPCSnapper: sound for Rhapsody 5.6 on the Power Mac G4 MDD

PPCSnapper is a DriverKit `IOAudio` driver for the TAS3004 ("snapper") codec
of the Power Mac G4 MDD (PowerMac3,6, booted with the PowerMac3,1 identity).
It plays sound only: 44.1 kHz, 16-bit, stereo. It supports volume and mute,
and mutes the speaker amplifier while headphones (or a line-out plug) are
inserted.
There is no recording. Sounds at other rates (for example the 22 kHz system
beeps) are converted by Rhapsody's own audio code.

Version 0.1. It was built and first tested in an emulator that has no
TAS3004. On the owner's MDD it has since been reported working: sound from
the internal speaker, volume set from the Sound preferences, and loading at
boot. On a system freshly installed from the patched installer disc
(rhapsody-patcher-mdd-linux), the package was installed through the graphical
Installer and sound worked after a restart (also the owner's report). The
keyboard's volume keys do not work. Headphones and line-out have not
been tested, so the headphone detection and speaker muting described above
are unconfirmed on hardware. The driver binary in the release
(`PPCSnapper.config/PPCSnapper_reloc`, 88596 bytes, MD5
`4d672d227fd7cf15dbdfe838c1cc18d7`, in both the tar and the package) is the
build that ran on the owner's MDD.

## Files

The built driver and tools are attached to the release of this repository
(building them needs Apple's Mac OS X Server 1.0 developer tools inside
Rhapsody, see "Rebuilding"). The release holds:

| File | What it is |
|---|---|
| `PPCSnapper-bundle.tar` | The driver bundle `PPCSnapper.config/` (`PPCSnapper_reloc`, `Default.table`, `English.lproj/Localizable.strings`). Unpack it into `/private/Drivers/ppc/`. The ownership (root/wheel) and read-only modes that `driverLoader` requires are already set in the tar. |
| `PPCSnapper-tools.tar` | `PPCSnapper-tools/`: `sndtest` (plays a test tone or a `.snd` file), `snapper-mode.sh` (switches between checks-only and normal mode), `snapper-boot.sh` (load at boot on or off), `snapper-log.sh` (collects the log lines into one report). |
| `PPCSnapper.pkg.tar` | The same driver and tools as an Installer package, `PPCSnapper.pkg` (see "Install with the package" below). |
| `install-pkg.sh` | Installs `PPCSnapper.pkg` from a shell, doing the same steps as Installer.app (the same file as `package/install-pkg.sh`). |

This directory holds the sources:

| Path | What it is |
|---|---|
| `PPCSnapper.drvproj/` | The driver's source code (see "Rebuilding" at the end). |
| `sndtest/sndtest.c` | Source of `sndtest`. |
| `tools/` | `snapper-mode.sh`, `snapper-boot.sh`, `snapper-log.sh`. |
| `package/` | Source of the package and its build script (see "Rebuilding the package"). |
| `host_test/` | A Linux unit test of the hardware layer against mocked hardware. |
| `alt/Default-matching.table` | An alternative table (see section 7). |

## Install with the package

`PPCSnapper.pkg.tar` holds `PPCSnapper.pkg`, a standard Mac OS X Server 1.x
Installer package built with Apple's `/usr/bin/package`. Installing it does
three things:

1. Puts `PPCSnapper.config` into `/private/Drivers/ppc/` (root/wheel,
   read-only).
2. Puts the tools into `/usr/local/snapper/PPCSnapper-tools/`: `sndtest`,
   the three scripts, `snapper-uninstall.sh` and `ReadMe.txt`.
3. Adds `driverLoader D=PPCSnapper` to `/etc/startup/0700_Devices`. The
   original is kept as `/etc/startup/0700_Devices.pre-snapper`.

The installation does not load the driver; restart to start it. If the
driver has never run on this particular machine, the manual procedure below
(steps 1–3) is still the cautious route, because it loads the driver by
hand before anything is changed at boot.

**Copy and unpack.** Get `PPCSnapper.pkg.tar` onto the MDD as in step 1,
then as root:

    cd /tmp && tar xpf PPCSnapper.pkg.tar

**Install with Installer.app.**

1. Log in on the GUI, open `/tmp` in the File Viewer and double-click
   `PPCSnapper.pkg`. From a Terminal, `open /tmp/PPCSnapper.pkg` does the
   same.
2. Click **Install**, keep "Install software in: /" and click **Install**
   again.
3. If you are not logged in as root, Installer asks for the administrator
   password. If it warns that the package "contains programs that will be
   run", click **Continue**.

**Or install from a shell** (no GUI needed):

    sh install-pkg.sh /tmp/PPCSnapper.pkg

Then restart. After the restart, look for the `PPCSnapper:` lines in
`/var/log/system.log` and test with
`/usr/local/snapper/PPCSnapper-tools/sndtest`.

Installing a second time is safe: the files are replaced and the boot line
is not added twice.

**Uninstall:**

    sh /usr/local/snapper/PPCSnapper-tools/snapper-uninstall.sh

then restart. The script:

- removes the boot line and restores `0700_Devices` (byte-identical to the
  original when nothing else was edited), then deletes the backup;
- removes the bundle, the tools and the Installer receipt
  (`/Local/Library/Receipts/PPCSnapper.pkg`).

It never unloads the running driver; the driver stays in memory until the
restart.

Installer.app's **Delete** button, used on the receipt
`/Local/Library/Receipts/PPCSnapper.pkg`, also works: it removes the files
and runs `PPCSnapper.post_delete`, which removes the boot line.

To go back to manual control without uninstalling, use
`sh snapper-boot.sh disable`.

## 1. Copy the files to the MDD

Boot Rhapsody normally (multi-user) and log in as root, or use `su`. The
network works, and Rhapsody has `wget` and `ftp`. On the Linux host:

    cd <folder holding the two .tar files> && python3 -m http.server 8000

Then on the MDD (replace LINUXHOST with the Linux machine's IP address):

    cd /tmp
    wget http://LINUXHOST:8000/PPCSnapper-bundle.tar
    wget http://LINUXHOST:8000/PPCSnapper-tools.tar

## 2. Install (nothing loads yet)

    cd /private/Drivers/ppc && tar xpf /tmp/PPCSnapper-bundle.tar
    mkdir -p /usr/local/snapper && cd /usr/local/snapper && tar xpf /tmp/PPCSnapper-tools.tar
    ls -l /private/Drivers/ppc/PPCSnapper.config     # files: r--r--r-- root wheel

The tools go under `/usr/local/snapper` because `/tmp` is emptied at boot.

## 3. First load, by hand

Do this after a normal boot. Do not enable loading at boot yet, so a bad
driver cannot stop the machine from starting.

**Step A: checks only.** The driver reads the device tree, checks every
address against the MDD's layout, and reads (but does not write) the KeyLargo
feature-control registers and the audio GPIOs. Then it declines.

    cd /usr/local/snapper/PPCSnapper-tools
    sh snapper-mode.sh probe
    driverLoader D=PPCSnapper
    grep PPCSnapper /var/log/system.log | tail -60

The last line should be
`PPCSnapper: Probe Only = Yes: all checks passed, nothing written to the hardware; declining`.
In this mode `driverLoader` reports failure (exit status 1); that is expected.
If any other `declining:` line appears, stop here and send the report
(section 6).

**Step B: attach.** You can do this in the same boot, straight after step A.

    sh snapper-mode.sh debug        # or "normal" for less logging
    driverLoader D=PPCSnapper
    grep PPCSnapper /var/log/system.log | tail -80

On success the log ends with
`PPCSnapper: attached: 44100 Hz 16-bit stereo output on TAS3004, ...`.
The driver then:

1. mutes the amplifiers;
2. enables the I2S0 cell and its 45 MHz clock;
3. sets 44.1 kHz with MCLK = 256 fs;
4. pulses the codec reset line;
5. writes the TAS3004 registers over I2C;
6. sets the volume to -24 dB.

The amplifiers are switched on when playback starts.

**Step C: play.**

    ./sndtest                        # 1 kHz tone, 3 s, at -12 dB full scale (quiet: codec is at -24 dB)
    ./sndtest -l                     # tone in the left channel only, then the right only
    ./sndtest -f 440 -t 5 -a 16000   # louder, longer
    ./sndtest /System/Library/Sounds/Basso.snd

Each run prints `sndtest: done (SNDWait returned 0)` when playback finishes.
Try the internal speaker, then headphones. The speaker should go quiet when
headphones are plugged in; detection is checked every 250 ms during playback.

## 4. Loading at boot (only after step 3 works)

    sh /usr/local/snapper/PPCSnapper-tools/snapper-boot.sh enable

This adds `driverLoader D=PPCSnapper` to `/etc/startup/0700_Devices`, after
the PPCAwacs/Burgundy attempts, and keeps the original file as
`/etc/startup/0700_Devices.pre-snapper`. `snapper-boot.sh disable` restores
it.

If the machine ever hangs at boot because of the driver:

1. Boot single-user (add `-s` to the boot-args).
2. Run `mount -uw /`.
3. Run `sh /usr/local/snapper/PPCSnapper-tools/snapper-boot.sh disable`,
   or `rm -rf /private/Drivers/ppc/PPCSnapper.config`.

## 5. Rules

- **Never unload the driver** (`kl_util -u` or `kl_util -d PPCSnapper`).
  In the emulator, unloading a DriverKit driver after it had been probed
  made the kernel panic at the next device registration. To try again,
  reboot.
- If hardware setup fails (for example the codec does not answer on I2C),
  the driver restores the KeyLargo bits it changed, leaves the amplifiers
  muted, and refuses to retry until the next boot.
- Changes to `Default.table` (by `snapper-mode.sh` or by hand) take effect at
  the next `driverLoader D=PPCSnapper`. That works after a declined attempt,
  but not once the driver has attached; then you need a reboot.

## 6. Reporting a problem

    sh /usr/local/snapper/PPCSnapper-tools/snapper-log.sh     # writes /tmp/snapper-report.txt

Include `/tmp/snapper-report.txt` (every `PPCSnapper:` line from system.log,
the `kl_util -s` status and the installed table) in the report, plus:

- the terminal output of `driverLoader D=PPCSnapper` and of `sndtest`;
- what you heard (nothing / tone / noise / clicks / wrong speed or pitch /
  one channel only) on the speaker and on headphones;
- whether the speaker muted when headphones went in.

The lines that matter most are these, in order:

- `DT: ...`: what the device tree shows.
- `read-only: KeyLargo FCR1 ...`: present only in probe mode.
- `I2S after: format 41190000 wordsizes 02000200, frame count A -> B`:
  this shows whether the I2S cell accepted the format and whether its frame
  counter moves.
- `i2c: ...` failures, if any.
- `start #1: ...`
- `dma start: ring pa ..., status ...`
- `dma progress: status ... cmdptr ...`: the first three blocks played.
- `dma stop: N blocks played`
- Any `ERROR` or `no progress` line.

## 7. Table keys (`/private/Drivers/ppc/PPCSnapper.config/Default.table`)

| Key | Default | Meaning |
|---|---|---|
| `"Debug Level"` | `"1"` | 0: errors only. 1: normal. 2: detailed (every I2C write, GPIO bytes, first descriptors). 3: every poll (very chatty). |
| `"Probe Only"` | `"No"` | `"Yes"`: run all checks, read registers, write nothing, decline. |
| `"Initial Attenuation"` | `"-24"` | Volume set at attach, in dB (-84 to 0; 0 = codec unity gain). |
| `"Poll Interval"` | `"20"` | Milliseconds between DMA progress checks (10 to 200). |
| `"Headphone Detect"` | `"Yes"` | `"No"` keeps the speaker on regardless of jacks. |
| `"Allow Other Machines"` | `"No"` | `"Yes"` accepts a device tree whose addresses differ from the MDD's. All other checks still apply. |

Edit the table as root: `chmod 644` it, edit, then `chmod 444` it again.
`driverLoader` refuses writable files.

`alt/Default-matching.table` (in this directory) is an alternative table
that binds to the `i2s-a`/`i2s` device node instead of loading without a
node. It is not installed and not needed. Use it only if asked.

## 8. Open Firmware checks (optional)

The driver logs everything it reads from the device tree, so none of this is
required. To check by hand that the audio nodes survive the boot script, at
the `0 >` prompt:

    dev /pci@f2000000/mac-io@17/i2s@10000/i2s-a@10000/sound  .properties
    dev /pci@f2000000/mac-io@17/i2c@18000/deq  .properties
    dev /pci@f2000000/mac-io@17/gpio@50  ls

## Rebuilding

In Rhapsody with the Mac OS X Server 1.0 developer tools installed:

    cd PPCSnapper.drvproj && gnumake
    strip -S PPCSnapper.config/PPCSnapper_reloc

`PPCSnapper.lksproj/compat/` supplies two headers that the 1.0 tools omit
(`driverkit/IOProperties.h` and `kern/queue.h`).

The release's `PPCSnapper-bundle.tar` holds `PPCSnapper.config/` owned by
root/wheel, with directories at mode 555 and files at 444 (`driverLoader`
refuses writable files), and `PPCSnapper-tools.tar` holds `PPCSnapper-tools/`
(root/wheel; the scripts 644, `sndtest` 755). Pack a rebuilt driver the same
way before using it with the steps above or with `package/build-pkg.sh`.

To build `sndtest`:

    cc -O -o sndtest sndtest.c -F/System/Library/PrivateFrameworks -framework SoundKit

`host_test/` holds a Linux unit test of the hardware layer. It runs against
mocked KeyLargo, I2S, DBDMA and KeyWest registers with the MDD's device tree:

    make -C host_test        # needs gcc-multilib

For this release it was run on Linux with GCC 13 (`-m32`): all checks passed.

## Rebuilding the package

As root inside Rhapsody, on any 1.x system (the developer tools are not
needed; `package`, `mkbom` and `lsbom` come with the base system):

    cd package          # this folder, with PPCSnapper-bundle.tar and PPCSnapper-tools.tar copied in
    sh build-pkg.sh PPCSnapper-bundle.tar PPCSnapper-tools.tar /tmp/pkgout

This produces `/tmp/pkgout/PPCSnapper.pkg` and `/tmp/pkgout/PPCSnapper.pkg.tar`.

`build-pkg.sh`:

1. Stages a root tree in `/tmp/PPCSnapper-root`, with root/wheel
   ownership, the bundle at 555/444 and the parent directories set to the
   modes they have on the system.
2. Runs `/usr/bin/package <root> PPCSnapper.info -d <outdir>`, which writes
   the `.pax.gz`, `.info`, `.bom` and `.sizes` files.
3. Copies in `PPCSnapper.post_install` and `PPCSnapper.post_delete`
   (mode 555).
4. Tars the result.
