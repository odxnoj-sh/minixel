#!/usr/bin/env python3
"""Validate El Torito layout and build/execute synthetic streamed kernels.

Default: host assembly + ISO byte checks. --guest: actual QEMU execution.
"""
import argparse, array, pathlib, shutil, struct, subprocess, tempfile, sys
ROOT = pathlib.Path(__file__).resolve().parent.parent

def run(*args, **kw):
    return subprocess.run(args, check=True, **kw)

def loader(d, blocks, end):
    run('gcc','-m32','-x','assembler-with-cpp',f'-DKBLOCKS={blocks}',f'-DKEND={end:#x}', '-c',str(ROOT/'kernel/boot.S'),'-o',str(d/'boot.o'))
    run('ld','-m','elf_i386','-Ttext','0x7c00','--oformat','binary',str(d/'boot.o'),'-o',str(d/'boot.bin'))
    assert 0 < (d/'boot.bin').stat().st_size <= 2048

def image(d, size, guest):
    blocks=(size+2047)//2048
    # Each dword has a unique value, detecting lost/reordered/duplicated sectors.
    words, tail=divmod(size-4096,4)
    padding=(-size)%2048
    asm=f""" .code32
.global _start
_start:
 cld
 mov $0x101000,%esi
 xor %edx,%edx
 mov ${words},%ecx
1: lodsl
 cmp %edx,%eax
 jne bad
 inc %edx
 loop 1b
 mov ${tail},%ecx
 test %ecx,%ecx
 jz 3f
2: lodsb
 cmp $0xa5,%al
 jne bad
 loop 2b
3: mov ${padding},%ecx
 test %ecx,%ecx
 jz 5f
4: lodsb
 test %al,%al
 jne bad
 loop 4b
5: mov $0x10,%eax
 jmp finish
bad:
 mov $0x11,%eax
finish:
 mov $0xf4,%dx
 outl %eax,%dx
 cli
6: hlt
 jmp 6b
"""
    (d/'test.S').write_text(asm)
    run('as','--32',str(d/'test.S'),'-o',str(d/'test.o'))
    run('ld','-m','elf_i386','-Ttext','0x100000','--oformat','binary',str(d/'test.o'),'-o',str(d/'kernel.bin'))
    code=(d/'kernel.bin').read_bytes()
    assert len(code)<4096
    values=array.array('I',range(words))
    assert values.itemsize==4
    if sys.byteorder!='little':values.byteswap()
    payload=code.ljust(4096,b'\0')+values.tobytes()+b'\xa5'*tail
    (d/'kernel.bin').write_bytes(payload)
    loader(d,blocks,0x100000+blocks*2048+4096)
    run('python3',str(ROOT/'tools/iso.py'),str(d/'boot.bin'),str(d/'kernel.bin'),str(d/'test.iso'))
    iso=(d/'test.iso').read_bytes(); boot=(d/'boot.bin').read_bytes()
    assert len(iso)==(24+blocks)*2048
    assert iso[23*2048:23*2048+len(boot)]==boot
    assert iso[24*2048:24*2048+size]==payload
    assert not any(iso[24*2048+size:])
    assert struct.unpack_from('<I',iso,16*2048+80)[0]==24+blocks
    cat=iso[22*2048:22*2048+64]
    assert sum(struct.unpack('<16H',cat[:32]))&65535==0
    assert struct.unpack_from('<H',cat,38)[0]==4
    assert struct.unpack_from('<I',cat,40)[0]==23
    if guest:
        q=subprocess.run(['qemu-system-i386','-accel','tcg','-cpu','pentium3','-m','32M','-cdrom',str(d/'test.iso'),'-boot','d','-display','none','-serial','none','-monitor','none','-nic','none','-no-reboot','-device','isa-debug-exit,iobase=0xf4,iosize=0x04'],timeout=90,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
        assert q.returncode==33,(q.returncode,q.stderr.decode(errors='replace'))
    print(f'{size} byte kernel: ISO layout PASS'+('; QEMU execution PASS' if guest else '; guest not run'))

def main():
    p=argparse.ArgumentParser();p.add_argument('--guest',action='store_true');a=p.parse_args()
    if a.guest and not shutil.which('qemu-system-i386'):raise SystemExit('QEMU unavailable; no guest test run')
    with tempfile.TemporaryDirectory() as tmp:
        d=pathlib.Path(tmp)
        for size in (8192,512001,1048577,3*1024*1024+123,16*1024*1024):image(d,size,a.guest)
        for size in (0,16*1024*1024+1):
            (d/'kernel.bin').write_bytes(b'\0'*size)
            r=subprocess.run(['python3',str(ROOT/'tools/iso.py'),str(d/'boot.bin'),str(d/'kernel.bin'),str(d/'invalid.iso')],capture_output=True)
            assert r.returncode and not (d/'invalid.iso').exists()
        print('Empty/oversized kernel rejection: PASS')
if __name__=='__main__':main()
