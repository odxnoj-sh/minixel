#!/usr/bin/env python3
"""Host tests of real MCC compiler/linker, not MINIXEL guest tests."""
import os,struct,subprocess,tempfile,runpy
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent
SHIM=runpy.run_path(str(ROOT/'tools/editorcompilertest.py'))['SHIM']
def u(b,p):return struct.unpack_from('<I',b,p)[0]
def run():
    with tempfile.TemporaryDirectory() as td:
        d=Path(td);(d/'shim.h').write_text(SHIM)
        s=(ROOT/'user/mcc.c').read_text().replace('#include "u.h"','#include "shim.h"').replace('struct stat ','struct mxstat ')
        (d/'mcc.c').write_text(s);subprocess.run(['cc','-O2',str(d/'mcc.c'),'-o',str(d/'mcc')],check=True)
        def cc(*args,ok=True):
            r=subprocess.run([str(d/'mcc'),*map(str,args)],cwd=d,capture_output=True,timeout=10)
            assert (r.returncode==0)==ok,(args,r.returncode,r.stderr);return r
        def src(name,s): (d/name).write_text(s)
        def obj(name,s): src(name+'.c',s);cc('-c',name+'.c','-o',name+'.o');return d/(name+'.o')
        def elf(p):
            b=p.read_bytes();assert b[:7]==b'\x7fELF\x01\x01\x01';assert u(b,28)==52
            n=struct.unpack_from('<H',b,44)[0];assert n in (1,2)
            for i in range(n):
                a=52+32*i;off,va,pa,fs,ms,flags,align=struct.unpack_from('<7I',b,a+4)
                assert u(b,a)==1 and fs==ms and off+fs<=len(b) and va==0x40000000+off and pa==va and align==4096
                assert flags==(5 if i==0 else 6)
                if i:assert off%4096==0 and off>=(u(b,68)+4095)&~4095
            return b
        def execute(p,want):
            b=bytearray(p.read_bytes());e=u(b,24)-0x40000000
            assert b[e:e+1]==b'\xe8' and b[e+5:e+16]==bytes.fromhex('89 c3 b8 08 00 00 00 cd 80 0f 0b')
            # Only syscall-free fixtures use this Linux exit adapter.
            b[e+8]=1;q=p.with_suffix('.linux');q.write_bytes(b);q.chmod(0o700)
            try:r=subprocess.run([str(q)],timeout=3)
            except OSError as ex:
                if ex.errno in (8,13):return 0
                raise
            assert r.returncode==want,(p,r.returncode,want);return 1
        a=obj('a','extern int counter; int step(int *); int main(void){int x=30;return step(&x)+counter;}')
        b=obj('b','int counter=5; int step(int *p){*p=*p+7;return *p;}')
        assert a.read_bytes()[:4]==b'MXO3' and b.read_bytes()[:4]==b'MXO3'
        assert a.stat().st_mode&0o111==0
        cc('--link','a.o','b.o','-o','ab');cc('--link','b.o','a.o','-o','ba')
        executed=0
        for name in ('ab','ba'):
            p=d/name;image=elf(p);assert struct.unpack_from('<H',image,44)[0]==2
            off=u(image,88);assert image[off:off+4]==struct.pack('<I',5)
            executed+=execute(p,42)
        # Inspect actual cross-unit relative call and global absolute relocations.
        ao=a.read_bytes();bo=b.read_bytes();text=u(ao,4);abase=116;bbase=abase+text
        rel=24+text+u(ao,8)+(u(ao,12)+u(ao,16))*44
        linked=(d/'ab').read_bytes();ds=u(linked,88)
        for i in range(u(ao,20)):
            at,kind,target=struct.unpack_from('<III',ao,rel+12*i);at+=abase
            if kind==1:
                assert linked[at-1]==0xe8
                dest=at+4+struct.unpack_from('<i',linked,at)[0];assert bbase<=dest<bbase+u(bo,4)
            elif kind==2:assert u(linked,at)==0x40000000+ds
        cases=[
          ('int g=5,a[4];int main(void){int *p=a;p[2]=37;return g+*(p+2);}',42),
          ('int main(void){int a[5],*p=a,*q=2+a;*(p+2)=40;return *q+(q-p);}',42),
          ('int main(void){int a=0,*p=0;p=&a;*p=21;return (a<<1)==42?42:1;}',42),
          ('int f(int *);int main(void){int a[2];a[1]=42;return f(a);}int f(int *p){return p[1];}',42),
          ('int main(void){int x=0;return (0&& (x=1))|| (1&&(x=42))?x:0;}',42),
          ('int main(void){return sizeof(int*)+sizeof(int)+34;}',42)]
        for i,(s,want) in enumerate(cases):
            name=f'direct{i}';src(name+'.c',s);cc(name+'.c','-o',name);elf(d/name);executed+=execute(d/name,want)
        # Built-in string address must be relocated after another translation unit.
        obj('hello','int greet(void){return puts("hello");}')
        obj('hmain','int greet(void);int main(void){return greet();}')
        cc('--link','hmain.o','hello.o','-o','hello');h=elf(d/'hello');idx=h.index(b'hello\n');assert bytes([0xb9])+struct.pack('<I',0x40000000+idx) in h
        bad=['int main(void){int *p=4;return 0;}','int main(void){int a;return *a;}','int main(void){int *p=0;return p;}','int f(int*);int f(int x){return x;}int main(void){return 0;}','int main(void){int a[4];a=0;return 0;}','int main(void){int *p=0,*q=0;return p+q;}','extern int x;int main(void){return x;}','int main(void){int *p=0;return p[ p ];}']
        for i,s in enumerate(bad):src('bad.c',s);cc('bad.c','-o',f'bad{i}',ok=False);assert not (d/f'bad{i}').exists()
        obj('wrong','int step(int x){return x;} int counter=5;')
        obj('missing','int absent(void);int main(void){return absent();}')
        obj('dup','int counter=7;')
        for i,files in enumerate([['a.o'],['a.o','wrong.o'],['missing.o'],['a.o','b.o','dup.o'],['a.o','a.o','b.o'],['b.o']]):
            cc('--link',*files,'-o',f'badlink{i}',ok=False);assert not (d/f'badlink{i}').exists()
        corrupt=[ao[:20],ao+b'X',b'NOPE'+ao[4:]]
        for pos,value in [(4,0xffffffff),(12,0xffffffff),(rel,0xffffffff),(rel+4,99),(rel+8,0xffffffff)]:
            x=bytearray(ao);struct.pack_into('<I',x,pos,value);corrupt.append(x)
        for i,x in enumerate(corrupt):
            (d/'corrupt.o').write_bytes(x);cc('--link','corrupt.o','b.o','-o',f'badobj{i}',ok=False);assert not (d/f'badobj{i}').exists()
        before=(d/'ab').read_bytes();cc('--link','a.o','b.o','-o','ab',ok=False);assert (d/'ab').read_bytes()==before
        print('MXO3 separate compilation, cross-unit calls/global relocations, typed pointers and RX/RW ELF segments: PASS')
        print(f'Negative source/link/object tests: {len(bad)+6+len(corrupt)}/ {len(bad)+6+len(corrupt)} PASS; existing output protected')
        print(f'Linux i386 execution (syscall-free exit adapter): {executed}/8; remaining cases not executed')
if __name__=='__main__':run()
