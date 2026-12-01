#!/usr/bin/env python3
"""Disposable QEMU guest: real compiler, linker, libc, large files and heap.
No host drive is attached. Never claims PASS if QEMU is unavailable.
"""
import os, select, shutil, subprocess, time
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent

def main():
    iso=ROOT/'dist/minixel.iso'
    if not iso.is_file():raise SystemExit('Build dist/minixel.iso first')
    if not shutil.which('qemu-system-i386'):raise SystemExit('QEMU missing: guest not tested')
    p=subprocess.Popen(['qemu-system-i386','-accel','tcg','-cpu','pentium3','-m','128M','-cdrom',str(iso),'-boot','d','-display','none','-monitor','none','-serial','stdio','-no-reboot','-nic','none'],stdin=subprocess.PIPE,stdout=subprocess.PIPE)
    def prompt():
        b=b'';deadline=time.monotonic()+120
        while not b.endswith(b'# '):
            left=deadline-time.monotonic()
            if left<=0 or not select.select([p.stdout],[],[],left)[0]:raise RuntimeError('guest timeout '+repr(b[-600:]))
            x=os.read(p.stdout.fileno(),8192)
            if not x:raise RuntimeError('guest stopped '+repr(b[-600:]))
            b+=x
            if len(b)>1024*1024:raise RuntimeError('excessive output')
        return b[:-2].replace(b'\r',b'').decode('ascii','replace')
    def cmd(s):
        p.stdin.write((s+'\n').encode());p.stdin.flush();out=prompt();assert out.startswith(s+'\n'),(s,out);return out[len(s)+1:]
    def expect(s,w):
        got=cmd(s);assert got==w,(s,got,w)
    def source(name,lines):
        for i,line in enumerate(lines):
            assert len(line)<120 and "'" not in line,line
            expect("echo '"+line+"' "+('>' if i==0 else '>>')+' /tmp/'+name+'.c','')
    try:
        prompt();assert 'r2' in cmd('mcc --version')
        source('large',['int data[80000];','int step(int x) { data[79999]=x; return data[79999]; }'])
        source('main',['#include <stdio.h>','#include <stdlib.h>','#include <string.h>','int step(int);','int main(void) {','char *e; double x=strtod("1.25!",&e);','if (x!=1.25 || *e!=33) return 1;','if (step(42)!=42) return 2;','char *p=malloc(8*1024*1024);','if (!p) return 3;','p[8388607]=42;','if (p[8388607]!=42) return 4;','free(p);','FILE *f=fopen("/tmp/bigfile","wb+");','if (!f || fseek(f,300000,SEEK_SET)) return 5;','if (fputc(42,f)!=42 || fseek(f,-1,SEEK_END)) return 6;','if (fgetc(f)!=42 || ungetc(7,f)!=7 || fgetc(f)!=7) return 7;','if (fclose(f)) return 8;','printf("%.2f %lld\\n",x, strtoll("4294967296",0,10));','return 42;','}'])
        expect('mcc /tmp/large.c -o /tmp/large.o -c; echo $?','0\n')
        expect('mcc -I /usr/include /tmp/main.c -c -o /tmp/main.o; echo $?','0\n')
        expect('echo /tmp/main.o /tmp/large.o /usr/lib/crt0.o /usr/lib/libc.mxa > /tmp/objs','')
        expect('mcc --link @/tmp/objs -o /tmp/stress; echo $?','0\n')
        expect('/tmp/stress; echo $?','1.25 4294967296\n42\n')
        print('native MCC response file, >128KiB object/ELF, libc, 8MiB heap, sparse seek and float formatting: PASS')
    finally:
        p.terminate()
        try:p.wait(timeout=3)
        except subprocess.TimeoutExpired:p.kill();p.wait()
if __name__=='__main__':main()
