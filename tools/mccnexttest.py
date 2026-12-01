#!/usr/bin/env python3
"""Compile actual mcc on host. On Linux x86, execute pure-arithmetic ELF32 with exit ABI adapter."""
import os, platform, re, struct, subprocess, tempfile
from pathlib import Path
root=Path(__file__).resolve().parent.parent
# Load the existing POSIX I/O shim without running the old test suite.
import runpy
from mccemu import execute
shim=runpy.run_path(str(root/'tools/editorcompilertest.py'))['SHIM']
source=(root/'user/mcc.c').read_text().replace('#include "u.h"','#include "shim.h"').replace('struct stat ', 'struct mxstat ')
good=[('int f(int);int main(void){return f(7);}int f(int n){return n*6;}',42),
      ('int f(int);int g(int);int f(int n){if(n==0)return 42;return g(n-1);}int g(int n){if(n==0)return 42;return f(n-1);}int main(void){return f(8);}',42),
      ('int f(int a,int b);int f(int,int);int main(void){return f(50,8);}int f(int a,int b){return a-b;}',42),
      ('int unused(int);int main(void){return 42;}',42),
      ('/*'+'x'*10000+'*/\n'+'\n'.join('int f%d(void){return %d;}'%(i,i) for i in range(80))+'\nint main(void){return f42();}',42)]
bad=['int f(int);int main(void){return f(1);}', 'int f(int);int f(int,int);int main(void){return 0;}', 'int f(int){return 0;}int main(void){return 0;}', 'int f(void){return 0;}int f(void){return 0;}int main(void){return 0;}', 'int main(void);', 'int main(void){return absent(1);}', 'int f(int);int main(void){return f();}int f(int a){return a;}']
with tempfile.TemporaryDirectory() as td:
    d=Path(td);(d/'shim.h').write_text(shim);(d/'mcc.c').write_text(source)
    subprocess.run(['cc','-O2',str(d/'mcc.c'),'-o',str(d/'mcc')],check=True)
    def compile(s,p):
        (d/'input.c').write_text(s);return subprocess.run([str(d/'mcc'),str(d/'input.c'),'-o',str(p)],capture_output=True,timeout=10)
    executed=0
    for i,(s,want) in enumerate(good):
        p=d/f'good{i}';r=compile(s,p);assert r.returncode==0,r.stderr
        b=bytearray(p.read_bytes());assert b[:7]==b'\x7fELF\x01\x01\x01'
        assert struct.unpack_from('<I',b,68)[0]==len(b)
        assert execute(bytes(b))==(want,b''),s
        # The generated entry stub calls main then uses MINIXEL EXIT=8.
        # For these syscall-free programs only, change that final syscall to Linux exit=1.
        e=struct.unpack_from('<I',b,24)[0]-0x40000000
        assert b[e]==0xe8 and b[e+5:e+16]==bytes.fromhex('89 c3 b8 08 00 00 00 cd 80 0f 0b')
        main=e+5+struct.unpack_from('<i',b,e+1)[0]
        assert b[main:main+3]==bytes.fromhex('55 89 e5')
        if i==0:
            # Verify argument slot reservation, immediate load and stack store.
            seq=bytes.fromhex("81 ec 04 00 00 00 b8 07 00 00 00 89 84 24 00 00 00 00 e8")
            call=main+9+len(seq)-1;assert b[main+9:call+1]==seq
            target=call+5+struct.unpack_from('<i',b,call+1)[0]
            assert main<target<e and b[target:target+3]==bytes.fromhex('55 89 e5')
        if platform.system()=='Linux' and platform.machine() in ('x86_64','i386','i686'):
            b[e+8]=1;p.write_bytes(b);p.chmod(0o700)
            try:r=subprocess.run([str(p)],timeout=3)
            except OSError as ex:
                if ex.errno not in (8,13):raise
            else:assert r.returncode==want,(s,r.returncode);executed+=1
    for i,s in enumerate(bad):
        p=d/f'bad{i}';r=compile(s,p);assert r.returncode!=0 and not p.exists(),(s,r)
    print(f'mcc: {len(good)} valid and {len(bad)} invalid translation units: PASS')
    print(f'i386 pure arithmetic executable tests with Linux exit adapter: {executed}/{len(good)}; not MINIXEL guest tests')
