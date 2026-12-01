#!/usr/bin/env python3
"""Boot a disposable, diskless MINIXEL VM and test actual native MCC output."""
import os,select,shutil,subprocess,time
from pathlib import Path
root=Path(__file__).resolve().parent.parent
iso=root/'dist/minixel.iso'
if not iso.is_file():raise SystemExit('Build dist/minixel.iso first')
if not shutil.which('qemu-system-i386'):raise SystemExit('qemu-system-i386 is required (not tested)')
p=subprocess.Popen(['qemu-system-i386','-accel','tcg','-cpu','pentium3','-m','32M','-cdrom',str(iso),'-boot','d','-display','none','-monitor','none','-serial','stdio','-no-reboot','-nic','none'],stdin=subprocess.PIPE,stdout=subprocess.PIPE)
def prompt():
    out=b'';deadline=time.monotonic()+30
    while not out.endswith(b'# '):
        left=deadline-time.monotonic()
        if left<=0 or not select.select([p.stdout],[],[],left)[0]:raise RuntimeError('guest prompt timeout '+repr(out[-512:]))
        data=os.read(p.stdout.fileno(),4096)
        if not data:raise RuntimeError('guest stopped '+repr(out[-512:]))
        out+=data
        if len(out)>65536:raise RuntimeError('excessive guest output')
    return out[:-2].replace(b'\r',b'').decode('ascii','replace')
def cmd(s):
    p.stdin.write((s+'\n').encode());p.stdin.flush();out=prompt()
    assert out.startswith(s+'\n'),(s,out)
    return out[len(s)+1:]
def expect(s,want):
    got=cmd(s);assert got==want,(s,got,want)
def source(name,lines):
    for i,line in enumerate(lines):
        assert "'" not in line
        expect("echo '"+line+"' "+('>' if not i else '>>')+' /tmp/'+name+'.c','')
try:
    prompt()
    source('a',['extern int counter;','int step(int *);','int main(void){int x=30;return step(&x)+counter;}'])
    source('b',['int counter=5;','int step(int *p){*p=*p+7;return *p;}'])
    expect('mcc -c /tmp/a.c -o /tmp/a.o; echo $?','0\n')
    expect('mcc -c /tmp/b.c -o /tmp/b.o; echo $?','0\n')
    expect('mcc --link /tmp/a.o /tmp/b.o -o /tmp/ab; echo $?','0\n')
    expect('/tmp/ab; echo $?','42\n')
    expect('mcc --link /tmp/b.o /tmp/a.o -o /tmp/ba; echo $?','0\n')
    expect('/tmp/ba; echo $?','42\n')
    source('direct',['int g=5,a[4];','int main(void){int *p=a;p[2]=37;return g+*(p+2);}'])
    expect('mcc /tmp/direct.c -o /tmp/direct; echo $?','0\n')
    expect('/tmp/direct; echo $?','42\n')
    source('hello',['int greet(void){return puts("hello");}'])
    source('hmain',['int greet(void);','int main(void){return greet();}'])
    expect('mcc -c /tmp/hello.c -o /tmp/hello.o; echo $?','0\n')
    expect('mcc -c /tmp/hmain.c -o /tmp/hmain.o; echo $?','0\n')
    expect('mcc --link /tmp/hmain.o /tmp/hello.o -o /tmp/hello; echo $?','0\n')
    expect('/tmp/hello; echo $?','hello\n0\n')
    out=cmd('mcc --link /tmp/a.o -o /tmp/bad; echo $?');assert out.endswith('1\n'),out
    expect('test -e /tmp/bad; echo $?','1\n')
    source('typed',['typedef struct P{short x,y;} P;', 'typedef int (*Op)(P*);','static int sum(P*p){return p->x+p->y;}', 'int main(void){P p={20,22};Op op=sum;return op(&p);}'])
    expect('mcc /tmp/typed.c -o /tmp/typed; echo $?','0\n')
    expect('/tmp/typed; echo $?','42\n')
    source('staticdata',['int step(int);','int (*cb)(int)=step;','extern int g;int *p=&g;','int main(void){return cb(*p);}'])
    source('staticfunc',['int g=40;int step(int n){return n+2;}'])
    expect('mcc -c /tmp/staticdata.c -o /tmp/staticdata.o; echo $?','0\n')
    expect('mcc -c /tmp/staticfunc.c -o /tmp/staticfunc.o; echo $?','0\n')
    expect('mcc --link /tmp/staticdata.o /tmp/staticfunc.o -o /tmp/statically; echo $?','0\n')
    expect('/tmp/statically; echo $?','42\n')
    source('argv',['int main(int n,char **a){return n==2&&a[2]==0?42:1;}'])
    expect('mcc /tmp/argv.c -o /tmp/argv; echo $?','0\n')
    expect('/tmp/argv hello; echo $?','42\n')
    source('hdr',['#ifndef HDR','#define HDR','#define CAT(a,b) a##b','#define SUM(a,b) ((a)+(b))','#endif'])
    source('prep',['#include "hdr.c"','#include "hdr.c"','#if defined(HDR) && (1ULL<<40)>0','struct S{unsigned a:5,b:6;};','int main(void){struct S s={20,22};return SUM(s.a,s.b);}','#else','#error header failed','#endif'])
    expect('mcc -E /tmp/prep.c -o /tmp/prep.i; echo $?','0\n')
    expect('mcc /tmp/prep.c -o /tmp/prep; echo $?','0\n')
    expect('/tmp/prep; echo $?','42\n')
    source('vararg',['typedef char *va_list;','#define va_start(ap,last) ((ap)=(char*)&(last)+4)','#define va_arg(ap,T) (*(T*)((ap+=4)-4))','int total(int a,...){va_list ap;va_start(ap,a);return a+va_arg(ap,int); }'])
    source('varmain',['int total(int,...);','int main(void){return total(20,22);}'])
    expect('mcc -c /tmp/vararg.c -o /tmp/vararg.o; echo $?','0\n')
    expect('mcc -c /tmp/varmain.c -o /tmp/varmain.o; echo $?','0\n')
    expect('mcc --link /tmp/varmain.o /tmp/vararg.o -o /tmp/var; echo $?','0\n')
    expect('/tmp/var; echo $?','42\n')
    source('wide',['long long f(long long a){return a+42;}','int main(void){return f(1LL<<40)==(1LL<<40)+42?42:1;}'])
    expect('mcc /tmp/wide.c -o /tmp/wide; echo $?','0\n')
    expect('/tmp/wide; echo $?','42\n')
    source('fp',['double f(double x){return x/2.0;}','int main(void){return (int)f(84.0);}'])
    expect('mcc /tmp/fp.c -o /tmp/fp; echo $?','0\n')
    expect('/tmp/fp; echo $?','42\n')
    source('agg',['struct S{int x;};','struct S f(struct S a){a.x+=2;return a;}'])
    source('aggmain',['struct S{int x;};struct S f(struct S);','int main(void){struct S a={40};return f(a).x;}'])
    expect('mcc -c /tmp/agg.c -o /tmp/agg.o; echo $?','0\n')
    expect('mcc -c /tmp/aggmain.c -o /tmp/aggmain.o; echo $?','0\n')
    expect('mcc --archive /tmp/agg.o -o /tmp/lib.mxa; echo $?','0\n')
    expect('mcc --link /tmp/aggmain.o /tmp/lib.mxa -o /tmp/agg; echo $?','0\n')
    expect('/tmp/agg; echo $?','42\n')
    print('Native QEMU MCC: wide integers, x87, aggregate ABI and archive linking: PASS')
    print('Native QEMU MCC: preprocessing, bitfields and variadic separate compilation: PASS')
    print('Native QEMU MCC: separate compilation, typed aggregates, function pointers, data relocations, argc/argv and prior cases: PASS')
finally:
    p.terminate()
    try:p.wait(timeout=2)
    except subprocess.TimeoutExpired:p.kill();p.wait()
