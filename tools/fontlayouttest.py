#!/usr/bin/env python3
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parent.parent
font=bytes.fromhex((root/'font/bunix.hex').read_text())
console=bytes.fromhex((root/'font/courier.hex').read_text())
code=r"""
#include <assert.h>
#include <stdio.h>
#define main wm_main
#include "user/wm.c"
#undef main
uchar _binary_build_font_start[]={@FONT@};
uchar _binary_build_consolefont_start[]={@CONSOLE@};
static uchar buf[1920*1080];
static char hist[HISTORY*240];
int main(void){
 W=1920;H=1080;scale=1;termscale=2;pixels=buf;COLS=W/CW;
 termfont=2;inkw=8;inkh=12;termw=8;termh=14;COLS=W/CW;
 imported[('A'-32)*24]=0x81;
 assert(CW==16&&CH==28&&TBAR==12);
 termglyph(10,10,'A',TEXT);
 for(int y=10;y<12;y++)for(int x=10;x<26;x++)assert(buf[y*W+x]==((x<12||x>=24)?TEXT:BLACK));
 struct window*q=windows;q->lines=hist;q->x=20;q->y=20;q->w=200;q->h=TBAR+U(4)+CH-1;
 assert(rows(q)==0&&minh()>=TBAR+U(4)+CH);
 q->h++;assert(rows(q)==1);focus=0;q->length[0]=1;hist[0]='A';
 frame(0);assert(buf[(q->y+q->h)*W+q->x+4]==BLACK);
 termfont=0;inkw=5;inkh=7;termw=6;termh=10;
 fill(0,0,W,H,BLACK);termglyph(10,10,'A',TEXT);
 for(int y=0;y<14;y++)for(int x=0;x<10;x++)assert(buf[(10+y)*W+10+x]==((_binary_build_font_start[('A'-32)*16+1+2*(y/2)]&(64>>(x/2)))?TEXT:BLACK));
 puts("Independent terminal scale, NT and Bunix bitmap cells, short-window bounds: PASS");return 0;
}
"""
with tempfile.TemporaryDirectory() as td:
 p=Path(td)/'t.c';p.write_text(code.replace('@FONT@',','.join(map(str,font))).replace('@CONSOLE@',','.join(map(str,console))))
 exe=Path(td)/'t';subprocess.run(['gcc','-O2','-fno-builtin','-ffunction-sections','-fdata-sections','-Wno-pointer-to-int-cast','-I'+str(root),str(p),'-Wl,--gc-sections','-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
