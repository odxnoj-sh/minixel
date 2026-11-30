#!/usr/bin/env python3
"""Exercise the actual MXW decoder and scaled cursor on the host, without QEMU."""
from pathlib import Path
import importlib.util, random, subprocess, tempfile
ROOT=Path(__file__).resolve().parent.parent
spec=importlib.util.spec_from_file_location('wallpaper',ROOT/'tools/wallpaper.py')
wallpaper=importlib.util.module_from_spec(spec);spec.loader.exec_module(wallpaper)
src=(ROOT/'user/wm.c').read_text()
codec=src[src.index('struct wallreader {'):src.index('static int loadindexed(')]
cursor=src[src.index('static void cursor(void){'):src.index('static void damage(')]
save=src[src.index('static void restorecursor(void){'):src.index('static void overlay(')]
CODE=r'''
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <string.h>
typedef unsigned char uchar;
static int read(int fd, void *b,int n){(void)fd;size_t got=fread(b,1,n,stdin);return ferror(stdin)?-1:(int)got;}
@CODEC@
int main(int ac,char**av){if(ac!=2)return 2;int n=atoi(av[1]);if(n<=0||n>691200)return 2;uchar *out=malloc(n);if(!out)return 2;struct wallreader r={0};int rc=walldecode(&r,out,n);if(!rc)fwrite(out,1,n,stdout);free(out);return rc?1:0;}
'''
CUR=r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef unsigned char uchar;
#define CURSOR_W 8
#define CURSOR_H 12
#define WHITE 7
#define BLACK 0
static int W=64,H=48,mx,my,cursorscale=1,palettechanged=1;
static int savedx,savedy,savedw,savedh,savedcursor;
static uchar under[16*24], storage[64*48+2],before[64*48];
static uchar *pixels=storage+1;
static int clamp(int v,int lo,int hi){return v<lo?lo:v>hi?hi:v;}
static void fill(int x,int y,int w,int h,int color){for(int j=y;j<y+h&&j<H;j++)for(int i=x;i<x+w&&i<W;i++)if(i>=0&&j>=0)pixels[j*W+i]=color;}
@CURSOR@
static void damage(int x,int y,int w,int h){assert(x>=0&&y>=0&&w>=0&&h>=0&&x+w<=W&&y+h<=H);}
@SAVE@
int main(void){
 storage[0]=storage[sizeof(storage)-1]=0xa5;
 for(int scale=1;scale<=2;scale++)for(int bg=0;bg<256;bg+=17){
  cursorscale=scale;memset(pixels,bg,W*H);memcpy(before,pixels,W*H);
  mx=10;my=10;savecursor();assert(pixels[my*W+mx]==WHITE);assert(pixels[(my+scale)*W+mx+scale]==6);restorecursor();assert(!memcmp(pixels,before,W*H));
  mx=W-1;my=H-1;savecursor();restorecursor();assert(!memcmp(pixels,before,W*H));
 }
 assert(storage[0]==0xa5&&storage[sizeof(storage)-1]==0xa5);puts("Scaled cursor contrast, restoration and edge clipping: PASS");return 0;
}
'''
with tempfile.TemporaryDirectory() as td:
    d=Path(td)
    for name,code in [('codec',CODE.replace('@CODEC@',codec)),('cursor',CUR.replace('@CURSOR@',cursor).replace('@SAVE@',save))]:
        p=d/(name+'.c');p.write_text(code);subprocess.run(['gcc','-std=c99','-O2',str(p),'-o',str(d/name)],check=True)
    r=random.Random(123);samples=[bytes(range(224)),b'\x02'*691200,bytes(r.randrange(224) for _ in range(65537)),(b'\x10\x11\x12'*123+b'\x20')*100]
    for data in samples:
        packed=wallpaper.pack(data)
        got=subprocess.run([str(d/'codec'),str(len(data))],input=packed,capture_output=True,check=True).stdout
        assert got==bytes(x+32 for x in data)
        for bad in (packed[:-1],packed+b'\0'):
            assert subprocess.run([str(d/'codec'),str(len(data))],input=bad,capture_output=True).returncode==1
    for bad in (b'\x80\x00\x00',b'\x80\x01\x00',b'\x00\xff'):
        assert subprocess.run([str(d/'codec'),'3'],input=bad,capture_output=True).returncode==1
    print('MXW1 actual C decoder: round trips, malformed data, bounds: PASS',flush=True)
    subprocess.run([str(d/'cursor')],check=True)
