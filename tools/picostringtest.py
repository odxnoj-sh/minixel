#!/usr/bin/env python3
"""Exercise MCC-generated Picolibc memory/string routines under the i386 model."""
import argparse, tempfile
from pathlib import Path
from mxlibc import ROOT,build,invoke
from mccemu import CPU
from mxlibctest import Kernel

SOURCE=r'''
#include <string.h>
#include <libgen.h>
int main(void) {
    unsigned char a[40], b[40], c[40];
    int i,j,k,n;
    for (i=0;i<40;i++) b[i]=(unsigned char)(i*13+17);
    for (n=0;n<=32;n++) {
        for (i=0;i<40;i++) a[i]=99;
        if(memcpy(a+3,b+2,n)!=a+3) return 1;
        for(i=0;i<40;i++) if(a[i]!=(i>=3&&i<3+n?b[i-1]:99)) return 2;
        if(memcmp(a+3,b+2,n)) return 3;
        if(memset(a+2,0x1ff,n)!=a+2) return 4;
        for(i=0;i<n;i++) if(a[i+2]!=255) return 5;
        if(a[1]!=99) return 6;
    }
    for(i=0;i<9;i++) for(j=0;j<9;j++) for(n=0;n<=12;n++) {
        for(k=0;k<24;k++) a[k]=c[k]=(unsigned char)(k+21);
        for(k=0;k<n;k++) c[i+k]=(unsigned char)(j+k+21);
        if(memmove(a+i,a+j,n)!=a+i) return 7;
        for(k=0;k<24;k++) if(a[k]!=c[k]) return 8;
    }
    for(i=0;i<256;i++) {
        a[0]=0; a[1]=(unsigned char)i; a[2]=0; a[3]=(unsigned char)i;
        if(memchr(a+1,i+256,3)!=a+1) return 9;
        if(memchr(a+1,i,0)!=0) return 10;
        if(memchr(a,0,4)!=a) return 11;
        if(memchr(a+1,(i+1)&255,1)!=0) return 12;
        if(strchr((char*)a+1,i+256)!=(char*)a+1) return 13;
        if(strrchr((char*)a+1,i+256)!=(char*)a+1) return 14;
        b[0]=(unsigned char)((i+1)&255); b[1]=0;
        if((strcmp((char*)a+1,(char*)b)>0)!=(i==255)) return 15;
        if((memcmp(a+1,b,1)>0)!=(i==255)) return 16;
    }
    if(strlen("")||strlen("abc")!=3||strnlen("abc",0)||strnlen("abc",2)!=2||strnlen("abc",99)!=3) return 17;
    if(strcpy((char*)a,"hello")!=(char*)a||strcmp((char*)a,"hello")) return 18;
    if(strcpy((char*)a,"")!=(char*)a||a[0]) return 19;
    if(strspn("aaab","a")!=3||strspn("abc","")||strspn("","abc")) return 20;
    if(strcspn("abc","c")!=2||strcspn("abc","")!=3||strcspn("","a")) return 21;
    if(strchr("abc",'x')||strrchr("abc",'x')) return 22;
    if(strchr("abc",0)[0]||strrchr("abc",0)[0]) return 23;
    char p[]="/a//b///"; char q[]="a///"; char r[]="//";
    if(strcmp(basename(p),"b")||strcmp(dirname(q),".")||strcmp(dirname(r),"/")) return 24;
    return 42;
}
'''
def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--sanitize',action='store_true');a=ap.parse_args()
    with tempfile.TemporaryDirectory(prefix='picostring-') as td:
        d=Path(td);mcc,crt,lib=build(d,a.sanitize);src=d/'test.c';src.write_text(SOURCE)
        invoke(mcc,'-c','-I',ROOT/'libc/include',src,'-o',d/'test.o')
        invoke(mcc,'--link',d/'test.o',crt,lib,'-o',d/'test')
        cpu=CPU((d/'test').read_bytes());k=Kernel(cpu);r=cpu.run(limit=15000000,syscall=k.call)
        assert r==(42,b''),r
        print('Picolibc: r1 13 imported functions, 33 buffer lengths, 1053 overlap cases, 256 byte values, empty/boundary cases, path helpers PASS (i386 model)',flush=True)
if __name__=='__main__':main()
