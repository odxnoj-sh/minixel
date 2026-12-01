#!/usr/bin/env python3
"""Actual MCC host build and bounded machine-code interpretation, not a QEMU test.
The optional sanitizer build tests the compiler itself; the interpreter tests emitted ELF32.
"""
import argparse, os, random, runpy, struct, subprocess, tempfile
from pathlib import Path
from mccemu import execute
ROOT=Path(__file__).resolve().parent.parent

VALID=[('int main(void){return 42;}', 42),
 ('int main(void){int x=30;int *p=&x;*p+=12;return x;}', 42),
 ('typedef struct S { char a; short b; int c; } S; int main(void){S x; x.a=2;x.b=10;x.c=30;return x.a+x.b+x.c;}',
  42),
 ('union U{int n;unsigned char bytes[4];};int main(void){union U u;u.n=0;u.bytes[0]=42;return u.n;}', 42),
 ('enum E { A=40,B,C };int main(void){enum E e=C;return e;}', 42),
 ('int main(void){unsigned int a=0xffffffffu;return (a/2u==0x7fffffffu && a>0 && (a>>31)==1)?42:1;}', 42),
 ('int main(void){int a[2][3];a[1][2]=42;return a[1][2];}', 42),
 ('struct N{int v;struct N *next;};int main(void){struct N a,b; a.next=&b;b.v=42;return a.next->v;}', 42),
 ('int main(void){int x=40;{int x=0;x++;}return ++x+1;}', 42),
 ('int main(void){int x=40;switch(x){case 40:x+=2;break;default:x=1;}return x;}', 42),
 ('int main(void){char a=255;unsigned char b=255;short c=65535;return a==-1&&b==255&&c==-1?42:1;}', 42),
 ('int main(void){int a=1;return sizeof(a++)==4&&a==1&&sizeof("abc")==4?42:1;}', 42),
 ('struct S{int x;char c;};int main(void){struct S a,b;a.x=40;a.c=2;b=a;return b.x+b.c;}', 42),
 ('int *f(int *p){return p;}int main(void){int a=42;return *f(&a);}', 42),
 ('int main(void){int a[3],*p=a,**q=&p;*(*q+1)=42;return a[1];}', 42),
 ('int main(void){int i=0,x=0;do {i++;if(i==2)continue;x+=14;}while(i<4);return x;}', 42),
 ('int main(void){int x=40;return x+++1+1;}', 42),
 ('int main(void){typedef unsigned char U;U x=42;return x;}', 42),
 ('int main(void){return (int)(unsigned char)298;}', 42),
 ('int main(void){char *s="abc";return s[1]-56;}', 42),
 ('int main(void){return 052;}', 42),
 ('int f(int a){return a+2;}int main(void){int (*p)(int)=f;return p(40);}', 42),
 ('typedef int (*F)(int);int f(int n){return n+2;}int apply(F cb,int n){return cb(n);}int main(void){return '
  'apply(&f,40);}',
  42),
 ('int f(int a){return a+2;}struct S{int (*cb)(int);};int main(void){struct S s;s.cb=&f;return s.cb(40);}', 42),
 ('int f(int n){return n+2;}int main(void){int (*a[2])(int);a[0]=f;return (*a[0])(40);}', 42),
 ('int main(void){int a[2][3];int (*p)[3]=a;p[1][2]=42;return a[1][2];}', 42),
 ('int get(int a[][3]){return a[1][2];}int main(void){int a[2][3];a[1][2]=42;return get(a);}', 42),
 ('typedef int F(int);int f(int x){return x+2;}int main(void){F *p=f;return p(40);}', 42),
 ('int main(void){return sizeof(int (*)[3])+sizeof(int [3])+26;}', 42),
 ('int main(void){const int x=42;const int *p=&x;return *p;}', 42),
 ('int f(const int n);int f(int n){return n+2;}int main(void){return f(40);}', 42),
 ('typedef int *IP;int main(void){int x=42;const IP p=&x;return *p;}', 42),
 ('struct S{int x;};int main(void){struct S a;a.x=42;const struct S *p=&a;return p->x;}', 42),
 ('int main(void){volatile unsigned short x=42;return x;}', 42),
 ('struct S;const struct S *p;struct S{int a;};int main(void){struct S a;a.a=42;p=&a;return p->a;}', 42),
 ('int main(void){signed char a=255;return a+43;}', 42),
 ('int main(void){int x=42;int *const p=&x;const int *q=p;return *q;}', 42),
 ('enum E { A=1<<5,B=A+8,C=B+2 };int main(void){return C;}', 42),
 ('int a[3*2]={40,2};int main(void){return a[0]+a[1]+a[5];}', 42),
 ('struct S{char c;short n;int a[3];};struct S s={2,10,{30}};int main(void){return s.c+s.n+s.a[0]+s.a[2];}', 42),
 ('struct S{int n;char c;};int main(void){struct S s={40,2};return s.n+s.c;}', 42),
 ('int main(void){int a[2][2]={{40,2}};return a[0][0]+a[0][1]+a[1][1];}', 42),
 ('char s[]="abc";int main(void){char a[5]="ab";return s[2]-a[0]+40+a[4];}', 42),
 ('int step(int n){return n+2;}int (*cb)(int)=step;int main(void){return cb(40);}', 42),
 ('int g=42;const int *p=&g;int main(void){return *p;}', 42),
 ('const char *p="abc";int main(void){return p[1]-56;}', 42),
 ('int a[3]={1,42,3};int *p=a;int main(void){return p[1];}', 42),
 ('int x=(1?42:1/0);int main(void){return x;}', 42),
 ('int x=(0&&1/0)?1:42;int main(void){return x;}', 42),
 ('int main(void){const int x=40;const int y={2};return x+y;}', 42),
 ('union U{int x;char c[4];};union U u={42};int main(void){return u.x;}', 42),
 ('int main(void){return sizeof(char[2*3])+36;}', 42),
 ('static int a=40;static int f(int x){return x+a;}int main(void){return f(2);}', 42),
 ('int f(void){static int n=19;return ++n;}int main(void){return f()+f()+1;}', 42),
 ('int main(void){int x=0;for(int i=0;i<6;i++){x+=7;}return x;}', 42),
 ('int main(void){static int x=40;{static int x=2;return x+40;}}', 42),
 ('int f(void){static char x[4]="abc";return x[0];}int main(void){return f()-55;}', 42),
 ('int main(void){return sizeof(char)+sizeof(short)+sizeof(int)+sizeof(long)+sizeof(void*)+27;}', 42),
 ('struct S{char a;short b;int c;char d;};int main(void){struct S s;return sizeof(struct '
  'S)==12&&((unsigned)&s.b-(unsigned)&s)==2&&((unsigned)&s.c-(unsigned)&s)==4&&((unsigned)&s.d-(unsigned)&s)==8?42:1;}',
  42),
 ('union U{char a[5];int b;};int main(void){return sizeof(union U)+34;}', 42),
 ('int main(void){char a[]="\\x2a";return a[0];}', 42),
 ("int main(void){return '\\052';}", 42),
 ('int main(void){char a[4]="\\052" "a";return a[0];}', 42),
 ('int main(void){static int x=42;static int *p=&x;return *p;}', 42),
 ('int main(void){int x=42;int *p=&x;const int *q=&x;const int *r=1?p:q;return *r;}', 42),
 ('int main(void){int x=0;for(int i=0;i<4;i++){switch(i){case 1:continue;case '
  '2:x+=20;break;default:x+=11;}}return x;}',
  42),
 ('int main(void){int x=42;{int y=0;{int x=1;x++;}y++;}return x;}', 42),
 ('int main(void){unsigned short n=0xffff;return n==65535&&n+1==65536?42:1;}', 42),
 ('int main(void){unsigned x=0x80000000;return x>0&&x>>31==1?42:1;}', 42),
 ('typedef int F(int);F f;int f(int x){return x+2;}int main(void){return f(40);}', 42),
 ('struct P{const int a;int b;};int main(void){struct P p={40,2};return p.a+p.b;}', 42),
 ('int main(void){int n=0;int *p=&n;return sizeof((*p)++)==4&&n==0?42:1;}', 42)]
INVALID=['int main(void){const int x=0;x=1;return x;}',
 'int main(void){int x=0;const int *p=&x;*p=42;return x;}',
 'int main(void){const int x=0;int *p=&x;return 0;}',
 'int main(void){int x=0;int *const p=&x;p=0;return x;}',
 'int f(const int x){x=2;return x;}int main(void){return f(1);}',
 'struct S{const int x;};int main(void){struct S a,b;a=b;return 0;}',
 'int main(void){int **p=0;const int **q=p;return 0;}',
 'int main(void){int x=1;const int *p=&x;(*p)++;return x;}',
 'int main(void){break;}',
 'int main(void){continue;}',
 'int main(void){int a[0];return 0;}',
 'int main(void){int a[1025];return 0;}',
 'int main(void){int a[4];a=1;return 0;}',
 'int main(void){int a;return a[0];}',
 'int main(void){int a[2];return a[1;}',
 "int main(void){return 'ab';}",
 'int main(void){return 0x;}',
 'int main(void){int a[2]=1;return 0;}',
 'int main(void){return missing;}',
 'struct S{struct S a;};int main(void){return 0;}',
 'struct S;int main(void){struct S s;return 0;}',
 'struct S{int a;int a;};int main(void){return 0;}',
 'struct S{int a;};int main(void){struct S s;return s.missing;}',
 'int main(void){return sizeof(void);}',
 'int main(void){int a[2]={1,2,3};return 0;}',
 'int main(void){char a[2]="abc";return 0;}',
 'int x=1/0;int main(void){return x;}',
 'int x=2147483647+1;int main(void){return x;}',
 'int x=1<<32;int main(void){return x;}',
 'int x=1<<31;int main(void){return x;}',
 'int main(void){int x=1;static int *p=&x;return 0;}',
 'int main(void){int a;int (*p)(int)=&a;return 0;}',
 'int f(int);int main(void){int (*p)(int)=f;return p();}',
 'int main(void){int x=0;switch(x){case 1:break;case 1:break;}return x;}',
 'int main(void){case 1:return 0;}',
 'int main(void){int x=0;switch(x){default:break;default:break;}return 0;}',
 "int main(void){return '\\x100';}",
 "int main(void){return '\\777';}",
 'int main(void){return 09;}',
 'int main(void){return 123uu;}',
 'int main(void){int x=0;return sizeof(int());}',
 'int f(int);static int f(int x){return x;}int main(void){return 0;}',
 'static int main(void){return 0;}',
 'int main(void){return '
 '((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((0))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))));}',
 'int main(void){int x=0;{int y=2;}return y;}',
 'int main(void){for(int i=0;i<1;i++){}return i;}',
 'int main(void){const int x=1;int *p=&x;return 0;}']

VALID += [
    ('int main(void){int x=40;goto done;x=0;done:return x+2;}',42),
    ('int main(void){int x=0;again:x+=7;if(x<42)goto again;return x;}',42),
    ('int f(int n){if(n<2)return 1;return n*f(n-1);}int main(void){return f(5);}',120),
    ("int main(void){int a[64],i,s=0;for(i=0;i<64;i=i+1)a[i]=i&0xf;for(i=0;i<64;i=i+1){if(i==2)continue;if(i==5)break;s=s+a[i];}if(s==8&&(a[63]^0xf)==0&&('A'|1)==65&&~0==-1)return 43;return 99;}",43),
    ('int main(void){int i=0,j=0;for(;;){i=i+1;while(j<4){j=j+1;continue;}if(i==3)break;}return i+j;}',7),
]
INVALID += ['int main(void){goto missing;return 0;}', 'int main(void){a:;a:return 0;}', 'int main(int n){return n;}', 'int main(void){int x=0;return sizeof(int[0]);}']

def run(sanitize=False):
    with tempfile.TemporaryDirectory(prefix='mcc-types-') as td:
        d=Path(td)
        shim=runpy.run_path(str(ROOT/'tools/editorcompilertest.py'))['SHIM']
        (d/'shim.h').write_text(shim)
        code=(ROOT/'user/mcc.c').read_text().replace('#include "u.h"','#include "shim.h"').replace('struct stat ','struct mxstat ')
        (d/'host.c').write_text(code)
        flags=['-O2'] if not sanitize else ['-O1','-g','-fsanitize=address,undefined','-fno-sanitize-recover=all','-fno-omit-frame-pointer','-no-pie']
        subprocess.run(['cc',*flags,str(d/'host.c'),'-o',str(d/'mcc')],check=True)
        env=dict(os.environ,ASAN_OPTIONS='detect_leaks=0:abort_on_error=1',UBSAN_OPTIONS='halt_on_error=1')
        def command(*args,ok=True,extra_env=None):
            r=subprocess.run([str(d/'mcc'),*map(str,args)],cwd=d,env=dict(env,**(extra_env or {})),capture_output=True,timeout=8)
            assert r.returncode in (0,1,2),(args,r.returncode,r.stderr)
            assert b'AddressSanitizer' not in r.stderr and b'runtime error:' not in r.stderr,(args,r.stderr)
            if ok is not None:assert (r.returncode==0)==ok,(args,r.returncode,r.stderr)
            return r
        def compile(name,s,ok=True,obj=False):
            path=d/(name+'.c');path.write_text(s);out=d/(name+('.o' if obj else '.elf'))
            args=['-c'] if obj else []
            command(*args,path.name,'-o',out.name,ok=ok)
            if not ok:assert not out.exists()
            return out
        def result(path,want,out=b''):
            assert execute(path.read_bytes())==(want,out),(path,want)
        for i,(source,want) in enumerate(VALID):result(compile(f'good{i}',source),want)
        for i,source in enumerate(INVALID):compile(f'bad{i}',source,False)
        result(compile('puts','int main(void){puts("ab\\0ignored" "c");return 42;}'),42,b'ab\n')
        # Initial stack layout supplied by MINIXEL, including argv and optional envp.
        p=compile('argv','int main(int n,char **a){return n==2&&a[2]==0&&a[1][0]==42?42:1;}')
        assert execute(p.read_bytes(),[b'prog',b'*'])==(42,b'')
        p=compile('env','int main(int n,char *a[],char **e){return n==1&&a[1]==0&&e[0][0]==42&&e[1]==0?42:1;}')
        assert execute(p.read_bytes(),[b'prog'],[b'*'])==(42,b'')
        # Prior maximum stack fixture contains an uninitialized read, so compile only.
        compile('legacy_stack','int main(void){int a[1023],i=1;a[0]=2;a[i]=a[a[0]-1];return a[1];}')
        # Separate compilation, code/data relocations, static names, aggregate ABI mismatch.
        pairs=[
          ('extern int g;int step(int);int (*cb)(int)=step;int *p=&g;const char *s="ab";int main(void){return cb(*p)+s[0]-97;}', 'int g=40;int step(int n){return n+2;}'),
          ('typedef int (*F)(int);int apply(F,int);int step(int);int main(void){return apply(step,40);}', 'int apply(int (*f)(int),int n){return f(n);}int step(int n){return n+2;}'),
          ('static int x=20;static int f(void){return ++x;}int other(void);int main(void){return f()+other();}', 'static int x=20;static int f(void){return ++x;}int other(void){return f();}'),
          ('struct P{char a;int b;};extern struct P p;int main(void){return p.a+p.b;}', 'struct P{char a;int b;};struct P p={2,40};'),
          ('int f(const int);int main(void){return f(40);}', 'int f(int n){return n+2;}'),
        ]
        for i,(a,b) in enumerate(pairs):
            aa=compile(f'a{i}',a,obj=True);bb=compile(f'b{i}',b,obj=True)
            for j,order in enumerate(((aa,bb),(bb,aa))):
                p=d/f'linked{i}_{j}';command('--link',*(x.name for x in order),'-o',p.name);result(p,42)
        mismatches=[
          ('unsigned f(unsigned);int main(void){return f(1);}', 'int f(int x){return x;}'),
          ('extern short g;int main(void){return g;}', 'unsigned short g=1;'),
          ('struct P{char a;int b;};extern struct P p;int main(void){return p.b;}', 'struct P{int a;int b;};struct P p;'),
          ('int f(int (*cb)(int));int main(void){return 0;}', 'int f(int (*cb)(unsigned)){return 0;}'),
        ]
        for i,(a,b) in enumerate(mismatches):
            aa=compile(f'ma{i}',a,obj=True);bb=compile(f'mb{i}',b,obj=True);p=d/f'badlink{i}';command('--link',aa.name,bb.name,'-o',p.name,ok=False);assert not p.exists()
        # A private symbol in another object cannot resolve an external reference.
        aa=compile('private_a','int f(void);int main(void){return f();}',obj=True);bb=compile('private_b','static int f(void){return 42;}',obj=True);command('--link',aa.name,bb.name,'-o','private_bad',ok=False)
        # Malformed MXO2: truncation, size, relocation bounds/kind and duplicate relocation.
        b=bytearray((d/'a0.o').read_bytes());u=lambda off:struct.unpack_from('<I',b,off)[0]
        rel=24+u(4)+u(8)+(u(12)+u(16))*44
        malformed=[b[:20],b+b'X',b'MXO1'+b[4:]]
        for off,v in ((4,0xffffffff),(12,0xffffffff),(rel,0xffffffff),(rel+4,99),(rel+8,0xffffffff)):
            x=bytearray(b);struct.pack_into('<I',x,off,v);malformed.append(x)
        if u(20)>1:
            x=bytearray(b);x[rel+12:rel+24]=x[rel:rel+12];malformed.append(x)
        for i,x in enumerate(malformed):
            p=d/'broken.o';p.write_bytes(x);command('--link',p.name,'b0.o','-o',f'broken{i}',ok=False);assert not (d/f'broken{i}').exists()
        # Real GCC i386 layout oracle; no dependency on 32-bit system libraries.
        oracle='struct S{char a;short b;int c;char d;}; union U{char a[5];int b;}; _Static_assert(sizeof(struct S)==12,"S"); _Static_assert(__builtin_offsetof(struct S,b)==2,"b"); _Static_assert(__builtin_offsetof(struct S,c)==4,"c"); _Static_assert(__builtin_offsetof(struct S,d)==8,"d"); _Static_assert(sizeof(union U)==8,"U"); _Static_assert(sizeof(void*)==4,"ptr");'
        (d/'oracle.c').write_text(oracle);subprocess.run(['cc','-m32','-ffreestanding','-c',str(d/'oracle.c'),'-o',str(d/'oracle.o')],check=True)
        # Seeded differential test with the host C compiler (32-bit int expressions only).
        rng=random.Random(0x4d584343);checks=[];ops=['+','-','*','/','%','&','|','^','<<','>>','<','>','==','!=']
        for i in range(128):
            a=rng.randrange(2**32);op=rng.choice(ops);v=rng.randrange(1,32) if op in ('<<','>>') else rng.randrange(1,2**32)
            expr=f'({a}u {op} {v}u)';want=eval(f'{a} {"//" if op=="/" else op} {v}')&0xffffffff
            checks.append(f'if({expr}!={want}u)return {i+1};')
        diff='int main(void){'+''.join(checks)+'return 42;}'
        result(compile('diff',diff),42);subprocess.run(['cc','-O2',str(d/'diff.c'),'-o',str(d/'diff.host')],check=True);assert subprocess.run([str(d/'diff.host')],timeout=3).returncode==42
        # Bounded mutation fuzz: valid mutations may compile; failures must not leave output.
        tokens=['{','}','(',')','[',']',';','*','&','const','struct','enum','typedef','1','0','++','"x"','static','int','void','case','?','=',',']
        rng=random.Random(0x4d584f32);nmut=240
        for i in range(nmut):
            s=VALID[rng.randrange(len(VALID))][0];at=rng.randrange(len(s)+1);s=s[:at]+rng.choice(tokens)+s[min(len(s),at+rng.randrange(0,5)):]
            p=d/'mut.c';p.write_text(s);o=d/'mut.elf';o.unlink(missing_ok=True);r=command(p.name,'-o',o.name,ok=None)
            assert o.exists()==(r.returncode==0),(i,r.stderr)
        # Existing output and forced I/O failure protection.
        p=d/'good0.elf';before=p.read_bytes();command('good0.c','-o',p.name,ok=False);assert p.read_bytes()==before
        command('good0.c','-o','failed_write',ok=False,extra_env={'MX_FAIL_WRITE':'1'});assert not (d/'failed_write').exists()
        print(f'MCC type/initializer/control-flow programs: {len(VALID)+3}/{len(VALID)+3} PASS (bounded i386 interpreter)')
        print(f'Cross-unit executable tests: {2*len(pairs)}/{2*len(pairs)} PASS (bounded i386 interpreter)')
        print(f'Invalid source/link/object tests: {len(INVALID)+len(mismatches)+1+len(malformed)} PASS')
        print('GCC i386 layout oracle and 128 differential arithmetic expressions: PASS')
        print(f'Seeded compiler mutation tests: {nmut} PASS; sanitizer={sanitize}; not a MINIXEL guest test')
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--sanitize',action='store_true');run(p.parse_args().sanitize)
