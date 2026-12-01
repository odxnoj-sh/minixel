#!/usr/bin/env python3
"""Compile actual E820 and release helpers; no hardware emulation."""
from pathlib import Path
import re, subprocess, tempfile
root=Path(__file__).resolve().parent.parent
s=(root/'kernel/memory.c').read_text()
def between(a,b):
    i=s.index(a);return s[i:s.index(b,i)]
scan=between('static int bit(', 'void memory(void)')
release=between('void release(void *p)', 'void activate(')
code=r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <setjmp.h>
typedef unsigned int uint;
typedef unsigned char uchar;
#define PAGE 4096u
#define FRAMES 16384u
static uchar avail[FRAMES/8],busy[FRAMES/8];
static uint limit,memtotal,used,freehint;
static jmp_buf trap;
static void panic(const char *s){(void)s;longjmp(trap,1);}
@SCAN@
@RELEASE@
static void invalid(uintptr_t p){
    uint before=used;
    if(!setjmp(trap)){release((void *)p);assert(!"invalid release accepted");}
    assert(used==before);
}
int main(void){
    struct region map[]={{0,16*PAGE,1},{3*PAGE+1,1,2},{64*PAGE,4*PAGE,2},
       {20*PAGE+1,2*PAGE-1,1},{0xff000000ULL,0x100000,2},{0,0,2}};
    memscan(map,6);
    assert(limit==22&&memtotal==22*PAGE);
    assert(bit(avail,2)&&!bit(avail,3)&&bit(avail,4));
    assert(!bit(avail,20)&&bit(avail,21)&&!bit(avail,22));
    struct region reversed[]={map[1],map[0]};
    memscan(reversed,2);assert(limit==16&&!bit(avail,3));
    struct region cap[]={{(FRAMES-2)*PAGE,4*PAGE,1}};
    memscan(cap,1);assert(limit==FRAMES&&bit(avail,FRAMES-1));
    struct region shortmap[]={{1,2,1}};
    memscan(shortmap,1);assert(!limit&&!memtotal&&!bit(avail,0));
    struct region overflow[]={{~0ULL-1,4,1}};
    if(!setjmp(trap)){memscan(overflow,1);assert(!"overflow accepted");}
    memscan(map,6);set(busy,2,1);used=1;freehint=10;
    invalid(2*PAGE+1);invalid(3*PAGE);invalid(30*PAGE);
    release((void *)(uintptr_t)(2*PAGE));assert(!used&&!bit(busy,2)&&freehint==2);
    invalid(2*PAGE);
    puts("E820 rounding, overlap, reserved high ranges, cap, overflow and release invariants: PASS");
}
""".replace('@SCAN@',scan).replace('@RELEASE@',release)
with tempfile.TemporaryDirectory() as td:
    p=Path(td)/'test.c';p.write_text(code)
    subprocess.run(['cc','-O2','-Wno-pointer-to-int-cast',str(p),'-o',str(p.with_suffix(''))],check=True)
    subprocess.run([str(p.with_suffix(''))],check=True,timeout=10)
