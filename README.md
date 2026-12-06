# MINIXEL 0.4

A small, independent Unix-like operating system for i686. MINIXEL has its own
BIOS bootloader, protected-mode kernel, RAM filesystem, shell and native C
compiler (MCC), with an optional writable MINIX V3 disk root. It is not a
Linux or BSD distribution.

Release 0.4 uses syscall ABI 84. Under QEMU, use
`-nic user,model=rtl8139` and run `dhclient ether0` after boot.
`ifconfig`, `route`, `ping`, `host`, `nc`, `httpget` and `netstat`
use the network namespace. The native libc provides IPv4 stream and datagram
sockets, including loopback without an Ethernet device.
`httpsget` uses BearSSL 0.6 for certificate-validated TLS 1.2.

## System

- Ring-3 processes, paging, preemptive priority scheduling, fork/exec/wait,
  signals, process groups, sessions, pipes, PTYs and descriptor operations.
- RAM-backed VFS with directories, hard and symbolic links, sparse files,
  ownership, permissions, timestamps, named FIFOs and pathname-root confinement.
- Optional dual-bank IDE snapshots of `/home`; live `/kern` and `/proc` files,
  syscall tracing and memory/process inspection.
- Experimental MINIX V3 disk root (1 KiB blocks, primary IDE), BIOS disk boot,
  persistent files and directories; raw images mount read-only at `/minixel`.
  Unmarked MINIX images remain read-only; `/home` snapshots are unchanged.
- Native shell, PID 1 recovery, terminal modes and ordered descriptor redirection.
- MCC: native C compiler, preprocessor, static linker and archive writer;
  static libc SDK and selected portable Picolibc code, with binary64 math.
- 98 MCC-built sbase utilities in the port inventory; 25 curated replacements
  in the normal image. The `mz` command uses miniz for zlib streams.
- Optional native tiled/floating window manager with PS/2 input, bitmap fonts,
  configurable palettes and wallpapers. The text console is the default.

## Build

Requirements: GNU Make (4.3 or newer), GCC with a freestanding i686 backend,
GNU binutils, Python 3 and QEMU (`qemu-system-i386`) for guest tests. A 32-bit
host C library is not needed. The kernel and existing native runtime are built
with the host toolchain; sbase, miniz and the SDK are built through MCC.

From the source directory:

```sh
python3 tools/mxlibc.py --stage --replace-sdk
make -j4 iso
```

The bootable image is `dist/minixel.iso`. To rebuild miniz from its pinned
upstream source rather than rely on the staged executable:

```sh
git clone --depth 1 --branch 3.0.2 https://github.com/richgel999/miniz.git /tmp/minixel-miniz-3.0.2
python3 tools/mxports.py --only miniz --miniz-source /tmp/minixel-miniz-3.0.2 --stage --replace-staged
make -j4 iso
```

The expected miniz revision is
`293d4db1b7d0ffee9756d035b9ac6f7431ef8492`.

## Run

```sh
qemu-system-i386 -m 32M -cdrom dist/minixel.iso -boot d \
    -serial stdio -monitor none -nic none
```

For a Linux Wayland host with KVM and an SDL-enabled QEMU, use:

```sh
SDL_VIDEODRIVER=wayland qemu-system-i386 \
    -enable-kvm -cpu host -smp 1 -m 256M \
    -vga none -device VGA,vgamem_mb=64 -display sdl \
    -serial stdio -monitor none -cdrom dist/minixel.iso -boot d -nic none
```

The serial console accepts pasted commands and mirrors text output. `help`,
`fetch`, `mem`, `ps`, `ls /kern`, `cat /usr/share/abi` and `man` are useful
starting points. `wm` opens the graphical environment; Escape returns to text
mode. Default WM bindings are Super+Enter (terminal), Super+Q (close), Super+M
(minimize), Super+F (maximize), Super+J/K (focus cycle), Super+T (floating),
Super+H/L/U/S (move), and Super+Shift+H/L/U/S (resize). Super+arrows also
move and Super+Shift+arrows resize. Escape exits the WM. Super+R reloads bindings, gap, master and layout.
Use layout = grid for two windows per row, or layout = master for the
default master-stack arrangement. startup = /absolute/program selects
the first terminal application.
Super+left drag moves a window and Super+right drag resizes it. The
configuration at `/etc/wm.conf` controls resolution, scaling, fonts,
wallpaper, palette and layout spacing. User overrides belong in
`/home/.wmrc`. Keybindings use `bind.super+KEY = ACTION`; add `+shift` for
shifted combinations. Supported actions are `terminal`, `launch:/absolute/path`,
`close`, `minimize`, `maximize`, `focus-next`, `focus-prev`, `float`,
`move-up/down/left/right` and `resize-up/down/left/right`. For example:
`bind.super+e = launch:/bin/less`. Explicit duplicate bindings and unknown
keys, modifiers or actions make the configuration invalid.

`make run` uses a working IDE disk at `local/home.img`. Only `/home` persists;
run `sync` before shutdown or reboot. Back up existing snapshots before
upgrading from ABI 82 to ABI 84: the new timestamp-aware format can read older records,
but older kernels cannot read new records. Never attach a host block device.

## MINIX V3 disk root (experimental)

Unmarked raw MINIX V3 images are mounted read-only at `/minixel`. The
host image installer creates a BIOS MBR disk with a populated MINIX V3
root partition. Installed systems load the kernel from reserved sectors
and execute the base system from the disk filesystem. The embedded RAM
root remains available for Live ISO use and recovery; `/dev`, `/proc` and
`/kern` are synthetic kernel namespaces. `/minixel` is a persistent data
directory on installed systems. The boot greeting is emitted once by init,
not by every interactive shell.

```sh
python3 tools/mxlibc.py --stage --replace-sdk
make -j4 SBASE_DEFAULT=1 SBASE_SMOKE=0 iso diskboot
python3 tests/minixfstest.py --installer --guest
python3 tools/install.py local/minixel-root.img --fs-mib 32
qemu-system-i386 -m 128M -boot c -serial stdio -monitor none -nic none \
    -drive file=local/minixel-root.img,if=ide,index=0,format=raw
```

The host installer never overwrites a file or writes a physical device.
Host tests cover disk root promotion, sparse allocation, ordinary ENOSPC,
60-byte filenames, directory rename/replacement, open-file unlink, FIFO
metadata, and persistence. Existing READDIR and READDIRX wire layouts
remain available; passing c=1 requests the wider name layout. Rebuild the
MCC SDK and applications for the new libc dirent layout. Older snapshots
are readable; new snapshots with long names are not readable by old kernels.

Limits: 1 KiB blocks and zones, 32 MiB files, fixed namespace tables,
16-bit on-disk UID/GID and second-resolution timestamps. Special device
nodes, other block sizes, automatic atime persistence, online journal or
repair, native physical-disk installation and UEFI are not implemented.
An interrupted transaction leaves a dirty marker; an unlinked open inode
keeps it set until final close. Dirty or invalid root disks fall back to
RAM root. Native QEMU disk boot and reboot persistence passed. Linux fsck.minix
verified the extracted MINIX V3 partition after the guest test. Do not use valuable data in this experimental filesystem. Do not attach a host block device.

## Networking and HTTPS

Boot with `-nic user,model=rtl8139`; for TLS select a CPU with RDRAND
(e.g. `-cpu max` under QEMU TCG or `-cpu host` with KVM when supported)
and use a UTC guest RTC (`-rtc base=utc`). In the guest:

```sh
dhclient ether0
ifconfig
host example.org
httpget http://example.org/
httpsget https://valid-isrgrootx1.letsencrypt.org/
```

The default trust file `/etc/ca.der` contains concatenated DER certificates
for ISRG Root X1 and Sectigo Public Server Authentication Root E46.
`httpsget -C file.der` replaces the default set; repeat `-C` for additional
files. Each file may contain one DER certificate or a concatenated DER bundle.
TLS 1.2 uses ECDHE, RSA/ECDSA signatures and AES-128-GCM. HTTPS follows up to
five redirects, decodes chunked bodies and rejects HTTPS-to-HTTP downgrades.
Set the guest RTC to UTC and use a CPU with RDRAND. TLS 1.3 and IPv6 are
unsupported. To repeat the public endpoint checks, run
`python3 tests/test.py --letsencrypt` and `python3 tests/test.py --github-release`.

To rebuild the staged HTTPS client, obtain the official BearSSL 0.6 source
archive from https://bearssl.org/ and run:

```sh
python3 tools/mxports.py --only bearssl --bearssl-archive /path/to/bearssl-0.6.tar.gz --stage --replace-staged
make -j4 iso
```

The build checks the archive SHA-256:
`6705bba1714961b41a728dfc5debbe348d2966c117649392f8c8139efc83ff14`.

## Optional packages

On an installed MINIX V3 root, configure signed HTTPS repositories in
`/etc/mxp/repos.conf` and provision their public keys under `/etc/mxp/keys`.
Run `mxp update`, `mxp search`, then `mxp install NAME`. Optional commands
are installed in `/usr/local/bin`. Use `mxp list`, `mxp verify` and
`man mxp` to inspect the installation. The base configuration has no enabled
repositories. The local release collection includes cal, calweek, make,
paste, sed, sha256sum and tsort. See the [package format and publishing instructions](ports/mxp/README.md).

## Native C development

MCC can compile, link and execute programs inside MINIXEL. Its object and
archive formats are MXO3 and MXL1, not standard ELF relocatables or Unix ar.
Libc is linked explicitly; existing output files are not overwritten.

Inside the guest:

```sh
echo '#include <stdio.h>' > /tmp/hello.c
echo '#include <math.h>' >> /tmp/hello.c
echo 'int main(void){printf("%.6f\n",log(10));return 0;}' >> /tmp/hello.c
mcc -I /usr/include -c /tmp/hello.c -o /tmp/hello.o
mcc --link /tmp/hello.o /usr/lib/crt0.o /usr/lib/libc.mxa -o /tmp/hello
/tmp/hello
```

Expected output: `2.302585`.

## Verification

The ABI 84 baseline passed the strict integration gate. Native QEMU tests
cover networking, TLS certificate rejection and the GitHub Releases checksum
manifest download. The mxp suite uses a disposable MINIX V3 disk and a local
signed HTTPS repository. Installation, verification, upgrades, interrupted
downloads and recovery after reboot passed with 16 MiB of guest RAM.
See [STATUS](STATUS) for the current image verification record.

Run the acceptance gate to verify the exact current image:

```sh
python3 tests/mxnonnetgate.py --jobs 4 --final --miniz --miniz-source /tmp/minixel-miniz-3.0.2
python3 tests/minixfstest.py --installer --guest
python3 tests/test.py --network
```

The strict gate writes `dist/nonnet-final-results.json` with the ISO hash,
miniz provenance and test inventory. Native guest and host-model checks
are distinct. Reports from a prior image do not certify a rebuilt image.
This is not POSIX certification or physical-hardware validation.

Other targets: `make hosttest`, `make test`, `make size`, `make package`,
`make debug`, `make clean`. See [STATUS](STATUS) and
[DEVELOPMENT-ABI74](DEVELOPMENT-ABI74) for the development record.

## Scope and upstream code

MINIXEL is single-CPU and BIOS-based, with bounded kernel tables and a custom
static C ABI. Full ISO C/POSIX, threads, dynamic linking, arbitrary hardware
device nodes and full Picolibc integration are not implemented. Chroot is
pathname confinement, not a security sandbox. `bc` and `tftp` are excluded.
IPv4 networking and a limited TLS 1.2 client are implemented; IPv6,
USB, Wi-Fi and TLS 1.3 are not.

- [sbase](ports/sbase/MINIXEL.md), pinned revision `c546c3a5724c81cee9a11d816a38ccdf17472129`.
- [Picolibc](ports/picolibc/UPSTREAM.json), selected portable code at `ef746a4b07128a243c6ba0980fd518abac901678`.
- [miniz](ports/miniz/README), pinned 3.0.2 source build.
- [lwIP](vendor/lwip/COPYING), version 2.2.1.
- [BearSSL](ports/bearssl/LICENSE), version 0.6.
- Font notices: [Bunix](font/BUNIX-NOTICE) and [Courier](font/NOTICE).

Preserve upstream licenses, notices and provenance when redistributing.

## Screenshots

Screenshots from earlier 0.3 development builds.

![MINIXEL](images/01.png)

![MINIXEL](images/02.png)

![MINIXEL](images/03.png)

![MINIXEL](images/04.png)

![MINIXEL](images/05.png)

![MINIXEL](images/06.png)
