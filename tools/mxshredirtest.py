#!/usr/bin/env python3
"""Exercise the actual shell lexer and redirection helper against a host fd model."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
src = (ROOT / 'user/sh.c').read_text()
lexer = src[src.index('#define WORDS'):src.index('static int builtin')]
redir = src[src.index('struct redirect {'):src.index('static char paths')]
HARNESS = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { RD=0, WR=1, CREATE=4, TRUNC=8, APPEND=16 };
static int len(const char *s){return strlen(s);}
#define S(n,a,b,c) 12
static int slots[8], nopens, lastflags[8], fail;
static int mockopen(const char *s, int flags){
    if(!strcmp(s,"bad"))return -1;
    int fd=0;while(fd<8&&slots[fd]>=0)fd++;
    if(fd==8)return -1;
    lastflags[nopens]=flags;
    slots[fd]=10+nopens++;return fd;
}
static int mockdup(int from,int to){
    if(fail||from<0||from>=8||slots[from]<0||to<0||to>=8)return -1;
    slots[to]=slots[from];return to;
}
static int mockclose(int fd){slots[fd]=-1;return 0;}
#define open mockopen
#define dup mockdup
#define close mockclose
@LEXER@
@REDIR@
static void reset(void){for(int i=0;i<8;i++)slots[i]=i<3?i:-1;nopens=fail=0;}
static void check(char *s,int n,struct token *t){int end=0;assert(tokens(&s,t,&end)==n);assert(!*s);}
int main(void){
    struct token t[WORDS];
    check("echo 2>err 1>>out 0<in",7,t);
    assert(!strcmp(t[0].s,"echo")&&t[1].op=='>'&&t[1].fd==2&&!strcmp(t[2].s,"err"));
    assert(t[3].op=='A'&&t[3].fd==1&&t[5].op=='<'&&t[5].fd==0);
    check("echo 2 >out",4,t);assert(!strcmp(t[1].s,"2")&&t[2].fd==1);
    check("echo '2'>out",4,t);assert(!strcmp(t[1].s,"2")&&t[2].fd==1);
    check("missing 2>&1 | cat",4,t);assert(t[1].op=='D'&&t[1].fd==2&&t[1].source==1&&t[2].op=='|');
    check("cat <&0",2,t);assert(t[1].op=='D'&&t[1].fd==0&&t[1].source==0);
    char *bad[]={"echo 9>out","echo 12>out","echo 2>&9","echo 2>&1bad","echo 2>&"};
    for(int i=0;i<5;i++){char *p=bad[i];int end;assert(tokens(&p,t,&end)==-1);}
    struct cmd c={0};c.nr=2;
    struct redirect r[]={{"out",'>',1,-1},{0,'D',2,1}};
    reset();assert(!redir(&c,r));assert(slots[1]==10&&slots[2]==10&&slots[3]==-1);
    assert(lastflags[0]==(WR|CREATE|TRUNC));
    reset();struct redirect rev[]={r[1],r[0]};assert(!redir(&c,rev));assert(slots[1]==10&&slots[2]==1);
    reset();struct redirect twice[]={r[0],{"next",'A',1,-1}};assert(!redir(&c,twice));assert(nopens==2&&slots[1]==11&&lastflags[1]==(WR|CREATE|APPEND));
    reset();c.nr=1;struct redirect in[]={ {"in",'<',0,-1} };assert(!redir(&c,in));assert(slots[0]==10&&lastflags[0]==RD);
    reset();fail=1;assert(redir(&c,r)==-1&&slots[3]==-1);
    reset();struct redirect badfile[]={ {"bad",'>',2,-1} };assert(redir(&c,badfile)==-1&&slots[2]==2);
    puts("Shell lexer/redirection actual helpers PASS (host fd model; not QEMU)");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    p = Path(tmp) / 'test.c'
    p.write_text(HARNESS.replace('@LEXER@', lexer).replace('@REDIR@', redir))
    subprocess.run(['cc', '-std=c99', '-O2', '-fsanitize=undefined', str(p), '-o', str(p.with_suffix(''))], check=True)
    subprocess.run([str(p.with_suffix(''))], check=True)
