MINIXEL

Build with GNU Make, GCC with a 32-bit freestanding i686 backend, GNU
binutils and Python 3. No 32-bit host C library is needed. Set CC, AS and
LD on the make command line if using a cross toolchain.

make -j4        build the bootable ISO, blank data disk and local source archive
make run        boot with VGA, serial stdio and a working copy of the data disk
make debug      boot paused with a GDB listener on loopback port 1234
make test       execute the QEMU acceptance suite on dist/minixel.iso
make size       print artifact and runtime footprint measurements in bytes
make package    test the image and write dist/SHA256SUMS
make clean      remove build and distribution artifacts

The BIOS ISO boots on its own. Interactive shells print a short greeting.
At the prompt, run help for installed commands, ls /kern, ps, or
cat /usr/share/architecture. Run
cat /usr/share/abi for the native ABI.
Run check to exercise process and memory protection in the guest.

The optional disk is a raw IDE primary-master image. Use a working copy.
Only sync commits /home. Other directories live in RAM. make run keeps
its working disk in local/home.img across builds. Never supply a host
block device. The test suite creates temporary images inside build.

The local source archive includes the exact local mascot when present.
Public redistribution permission for the artwork has not been established.
The repository ignores root/usr/share/misc/mascot. Omit this file from
public packages pending permission. A build without it supports text-only
fetch. The WM uses the Bunix 5x7 bitmap supplied by Kanan. See
font/BUNIX-NOTICE. The text console uses the Courier bitmap; its license
notice is retained.
The host build packs them into VGA plane data. tools/raster.py recreates
the rows from a supplied Courier10PitchBT-Roman PFB using Ghostscript.

The BIOS CD loader, kernel, filesystem, C runtime and commands are built
from the sources here. No GRUB installation or external ISO tool is needed.

Release 0.2 includes a native RTL8139 driver and a freestanding lwIP
2.2.1 port. Protocol sources and their BSD license are in vendor/lwip.
With a QEMU RTL8139, run dhclient before network commands. The source
archive includes the selected protocol code and required headers.
Add -nic none for an isolated guest, or use
-netdev user,id=lan -device rtl8139,netdev=lan for wired networking.
shutdown halts the CPU. reboot resets the QEMU PC. Neither commits /home.

Run wm at the text prompt with QEMU standard VGA and a PS/2 mouse. The
text console remains the default; wm is optional. Escape returns to text
mode. Windows tile automatically; Super+Enter opens msh and Super+Q
closes the focused tile. Super+M minimizes; Super+F maximizes. See man wm.

Optional modes: wm -r 1920x1080 -s 2 (or -s auto, 1, 2, 3).
Use QEMU standard VGA with 16 MiB VRAM and 32 MiB guest RAM for
1080p testing. These are suggested resources, not measured minimums.
Escape exits wm; start it again to change mode or scale.

Super+T toggles only the focused window between tiled and floating modes;
its reserved tile remains empty while floating. Super+left drag moves,
Super+right drag resizes, and Super+Shift+arrow resizes from the keyboard.
Right-click offers orbit (wireframe cube) and beacon (pointer indicator).
They are built-in WM utilities, not independent graphical processes.
For a host-only geometry/rendering regression test: python3 tools/wmfasttest.py.
On a Wayland host with SDL support, the following is a useful test setup:
  SDL_VIDEODRIVER=wayland qemu-system-i386 -enable-kvm -cpu host -smp 1 \
    -m 64M -vga none -device VGA,vgamem_mb=64 -display sdl -full-screen \
    -cdrom dist/minixel.iso -boot d

## Screenshots

![MINIXEL](images/01.png)

![MINIXEL](images/02.png)

![MINIXEL](images/03.png)

![MINIXEL](images/04.png)

![MINIXEL](images/05.png)

![MINIXEL](images/06.png)

