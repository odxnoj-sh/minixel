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
mode. Super+Enter opens a terminal, Super+Q closes it, Super+T toggles floating
mode. See `man wm` for configuration and additional controls.

`make run` uses a working IDE disk at `local/home.img`. Only `/home` persists;
run `sync` before shutdown or reboot. Back up existing snapshots before
upgrading to ABI 82: the new timestamp-aware format can read older records,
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
RAM root. Native QEMU disk boot and persistence passed; independent Linux fsck
verification remains pending. Do not use valuable data in this experimental filesystem. Do not attach a host block device.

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

The default trust anchor is the single ISRG Root X1 DER certificate at
`/etc/ca.der`; `httpsget -C file.der` selects another trusted anchor.
TLS 1.2 uses ECDHE, RSA/ECDSA signatures and AES-128-GCM. Redirects,
chunked transfer encoding, TLS 1.3, IPv6 and arbitrary CA bundles are
not supported. RDRAND is required; there is no insecure entropy fallback.
The guest must have a correct clock. A successful public test endpoint
is not proof of compatibility with every HTTPS server.

To rebuild the staged HTTPS client, obtain the official BearSSL 0.6 source
archive from https://bearssl.org/ and run:

```sh
python3 tools/mxports.py --only bearssl --bearssl-archive /path/to/bearssl-0.6.tar.gz --stage --replace-staged
make -j4 iso
```

The build checks the archive SHA-256:
`6705bba1714961b41a728dfc5debbe348d2966c117649392f8c8139efc83ff14`.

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

On 2026-12-02 the ABI 84 release candidate passed the strict integration
gate (31 acceptance groups, no skips; 889.4 seconds), including native
compiler, libc, process, VFS, PTY, sbase, miniz and networking tests.
Required 8, 16 and 32 MiB shell boot probes passed. Two subsequent
installer runs passed native BIOS disk boot, disk-root MCC execution,
60-byte names and reboot persistence. Local TLS tests passed; real HTTP
and HTTPS to Let's Encrypt's ISRG Root X1 test server also passed.
The main letsencrypt.org URL returned TLS I/O error 31; broader HTTPS
compatibility remains unverified. Independent Linux fsck.minix was not
run because the checker was unavailable.

Re-run verification for the exact release image:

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
