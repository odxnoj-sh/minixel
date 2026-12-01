#!/usr/bin/env python3
"""Actual MCC host build, preprocessor differential tests and emitted i386 tests.
The host shim is not a MINIXEL guest; GCC is only the test oracle.
"""
import argparse, os, random, re, runpy, subprocess, tempfile
from pathlib import Path
from mccemu import execute
ROOT=Path(__file__).resolve().parent.parent

def run(sanitize=False):
    with tempfile.TemporaryDirectory(prefix='mcc-prep-') as td:
        d=Path(td); (d/'inc').mkdir()
        (d/'shim.h').write_text(runpy.run_path(str(ROOT/'tools/editorcompilertest.py'))['SHIM'])
        (d/'host.c').write_text((ROOT/'user/mcc.c').read_text().replace('#include "u.h"','#include "shim.h"').replace('struct stat ','struct mxstat '))
        flags=['-O2'] if not sanitize else ['-O1','-g','-fsanitize=address,undefined','-fno-sanitize-recover=all','-fno-omit-frame-pointer','-no-pie']
        subprocess.run(['cc',*flags,str(d/'host.c'),'-o',str(d/'mcc')],check=True)
        env=dict(os.environ,ASAN_OPTIONS='detect_leaks=0:abort_on_error=1',UBSAN_OPTIONS='halt_on_error=1')
        def cmd(*args,ok=True):
            r=subprocess.run([str(d/'mcc'),*args],cwd=d,env=env,capture_output=True,timeout=10)
            assert r.returncode in (0,1,2),(args,r.returncode,r.stderr)
            assert b'AddressSanitizer' not in r.stderr and b'runtime error:' not in r.stderr,(args,r.stderr)
            if ok is not None:assert (r.returncode==0)==ok,(args,r.stderr)
            return r
        (d/'inc/a.h').write_text('#ifndef A_H\n#define A_H\n#define A 20\n#include "b.h"\n#endif\n')
        (d/'inc/b.h').write_text('#define B 22\n#include "a.h"\n')
        # Small scalar-only va_list demonstration for MCC's variadic convention.
        va='typedef char *va_list;\n#define va_start(ap,last) ((ap)=(char*)&(last)+4)\n#define va_arg(ap,T) (*(T*)((ap+=4)-4))\n#define va_end(ap) ((ap)=0)\n'
        (d/'inc/va.h').write_text(va)
        fn='int total(int a,int b,...){va_list ap;va_start(ap,b);int c=va_arg(ap,int);int z=va_arg(ap,int);va_end(ap);return a+b+c+z;}'
        tests=[
            ('#include <a.h>\nint main(void){return A+B;}',['-Iinc']),
            ('#define ADD(a,b) ((a)+(b))\n#define T ADD\nint main(void){return T(20,22);}',[]),
            ('#define CAT(a,b) a ## b\n#define X(n) CAT(n,2)\nint main(void){int x2=42;return X(x);}',[]),
            ('#define STR(x) #x\nint main(void){char*s=STR(a+b);return s[1]==43?42:1;}',[]),
            ('#if defined(X) && X == 42\nint main(void){return X;}\n#else\n#error no\n#endif',['-DX=42']),
            ('#define V(a,...) a+(__VA_ARGS__)\nint main(void){return V(20,22);}',[]),
            ('#define F(x) ((x)+1)\nint main(void){return F(F(40));}',[]),
            ('#define A 4\\\n2\nint main(void){return A;}',[]),
            ('#if 0 && 1/0\n#error wrong\n#elif !UNKNOWN && (2*3==6)\nint main(void){return 42;}\n#endif',[]),
            ('int main(void){_Bool b=256;return b&&sizeof(b)==1?42:1;}',[]),
            ('_Bool b=256;int main(void){return b?42:1;}',[]),
            ('int main(void){int a[]={40,2};return a[0]+a[1];}',[]),
            ('int a[]={[4]=40,2};int main(void){return sizeof(a)==24?a[4]+a[5]:1;}',[]),
            ('struct S {int a,b,c;};struct S s={.c=40,.a=2};int main(void){return s.a+s.c+s.b;}',[]),
            ('struct S{int n;char bytes[];};int main(void){return sizeof(struct S)+38;}',[]),
            ('int main(void){int x=42;int *restrict p=&x;return *p;}',[]),
            ('#define F(a,b) a+b\nint main(void){return F(20,\n22);}',[]),
            ('#define G(x) x\n#define F(x) G(x)\nint main(void){return F(42);}',[]),
            ('#define A B\n#define B A\nint main(void){int A=42;return A;}',[]),
            ('#define GLUE(a,b) a##b\nint main(void){return GLUE(,42);}',[]),
            ('#define L __LINE__\n\nint main(void){return L+39;}',[]),
            ('#define X 1\n#undef X\n#define X 42\nint main(void){return X;}',[]),
            ('#ifdef X\n#error X still defined\n#endif\nint main(void){return 42;}',['-DX','-UX']),
            ('#define H "inc/a.h"\n#include H\nint main(void){return A+B;}',[]),
            ('#define a x\n#include <a.h>\nint main(void){return A+B;}',['-Iinc']),
            ('#if 0xffffffffffffffffULL / 3ULL == 0x5555555555555555ULL && (-7 % 3 == -1)\nint main(void){return 42;}\n#endif',[]),
            ('#if (1ULL<<63)>0 && (0?1/0:42)==42 && (1?1:1/0) && \'A\'==65\nint main(void){return 42;}\n#endif',[]),
            ('#if __MINIXEL__ && __MCC__\nint main(void){return 42;}\n#endif',[]),
            ('int main(void){char *s=__FILE__;return s[0]==\'t\'?42:1;}',[]),
            ('int main(void){int a=42;_Bool b=&a;return b?42:1;}',[]),
            ('int main(void){return ((_Bool)256)==1?42:1;}',[]),
            ('enum E{A=(_Bool)256};int main(void){return A+41;}',[]),
            ('struct P{int x,y;};int main(void){struct P a[]={{.y=20},{.x=22}};return a[0].y+a[1].x;}',[]),
            ('union U{int a,b;};union U u={.b=42};int main(void){return u.b;}',[]),
            ('#include <va.h>\n'+fn+'int main(void){return total(10,12,15,5);}',['-Iinc']),
            ('#include <va.h>\n'+fn+'typedef int (*F)(int,int,...);int main(void){F f=total;return f(10,12,15,5);}',['-Iinc']),
            ('#include <va.h>\nint f(int x,...){va_list ap;va_start(ap,x);int a=va_arg(ap,int);int *p=va_arg(ap,int*);return a+*p+x;}int main(void){short a=20;int b=20;return f(2,a,&b);}',['-Iinc']),
            ('int f(int x,...){return x;}int main(void){return f(42);}',[]),
            ('#define F(x) x\n#define A F\nint main(void){return A(A(42));}',[]),
        ]
        bit_tests=['struct S{unsigned a:5,b:6;};int main(void){struct S s={10,32};return s.a+s.b;}', 'struct S{signed int a:5;unsigned int b:6;};struct S s={-10,52};int main(void){return s.a+s.b;}', 'struct S{unsigned a:5,b:6;};int main(void){struct S s={10,30};s.b+=2;return s.a+s.b;}', 'struct S{unsigned a:5,b:6;};int main(void){struct S s={10,31};int x=s.b++;return s.a+s.b+x-31;}', 'struct S{unsigned a:5,b:6;};int main(void){struct S s={10,31};return s.a+ ++s.b;}', 'struct S{unsigned char a:3,b:5;short c;};int main(void){struct S s={3,9,30};return s.a+s.b+s.c;}', 'struct S{_Bool a:1,b:1;};int main(void){struct S s={0,1};s.b=256;return !s.a&&s.b?42:1;}', 'struct S{_Bool a:1,b:1;};struct S s={0,256};int main(void){return !s.a&&s.b?42:1;}', 'struct S{char c;unsigned int x:3;char y;};int main(void){struct S s={20,2,20};s.x=2;return s.c+s.x+s.y;}', 'struct S{char a;int:0;char b;};int main(void){struct S s={20,22};return sizeof(s)==5&&((char*)&s.b-(char*)&s)==4?s.a+s.b:1;}', 'struct S{unsigned int a:31;unsigned int b:2;};int main(void){struct S s={40,2};return sizeof(s)==8?s.a+s.b:1;}', 'union U{unsigned int a:6;unsigned char bytes[4];};int main(void){union U u={.a=42};return u.bytes[0];}', 'struct S{unsigned a:5;unsigned b:5;};int main(void){struct S s={.b=20,.a=22};return s.a+s.b;}', 'struct S{unsigned a:5;unsigned b:5;};struct S s={.b=20,.a=22};int main(void){return s.a+s.b;}', 'struct S{unsigned a:32;};int main(void){struct S s={0xffffffffu};return s.a==0xffffffffu?42:1;}', 'struct S{unsigned a:3;};int main(void){struct S s={7};return s.a+35;}', 'struct S{unsigned a:3;};int main(void){struct S s={7};return (s.a-8)<0?42:1;}', 'struct S{signed char a:3;unsigned char b:5;};int main(void){struct S s={-2,30};return s.a+s.b+14;}', 'struct S{unsigned short a:3,b:7;};int main(void){struct S s={2,40};return s.a+s.b;}', 'struct S{unsigned a:2;unsigned :3;unsigned b:6;};int main(void){struct S s={2,40};return s.a+s.b;}']
        tests += [(s,[]) for s in bit_tests]
        p=d/'t.c'; out=d/'t.elf'
        for i,(s,opts) in enumerate(tests):
            p.write_text(s);out.unlink(missing_ok=True);cmd(*opts,'t.c','-o','t.elf');assert execute(out.read_bytes())==(42,b''),(i,s)
        print(f'New macro/type/variadic executable tests: {len(tests)}/{len(tests)} PASS (bounded i386 interpreter)')
        # GCC i386 initialized-byte oracle for bitfield packing and padding.
        layouts=[
            'struct S{char a;unsigned b:3;unsigned c:13;char d;};struct S x={20,5,1234,13};',
            'struct S{unsigned char a:4;unsigned int b:12;unsigned short c:5;unsigned d:5;char e;};struct S x={3,0xabc,23,21,42};',
            'struct S{char a;unsigned int:0;char b;};struct S x={20,22};',
            'struct S{unsigned a:31;unsigned b:2;};struct S x={0x12345678,3};',
            'struct S{unsigned a:3;unsigned:4;unsigned b:5;};struct S x={5,21};',
            'struct S{signed char a:4;unsigned char b:4;unsigned short c:12;};struct S x={-3,13,0xabc};',
            'struct S{_Bool a:1,b:1;unsigned char c:6;};struct S x={0,1,42};',
            'union U{unsigned int a:6;unsigned char bytes[4];};union U x={.a=42};',
        ]
        for layout in layouts:
            p.write_text(layout);subprocess.run(['cc','-m32','-c','t.c','-o','oracle.o'],cwd=d,check=True)
            subprocess.run(['objcopy','-O','binary','--only-section=.data','oracle.o','oracle.bin'],cwd=d,check=True)
            raw=(d/'oracle.bin').read_bytes();assert raw
            checks=''.join(f'if(p[{i}]!={b})return {i+1};' for i,b in enumerate(raw))
            p.write_text(layout+f'int main(void){{unsigned char*p=(unsigned char*)&x;if(sizeof(x)!={len(raw)})return 99;{checks}return 42;}}');out.unlink(missing_ok=True);cmd('t.c','-o','t.elf');assert execute(out.read_bytes())==(42,b''),(layout,raw)
        print(f'GCC i386 bitfield size and initialized-byte layout: {len(layouts)}/{len(layouts)} PASS')
        (d/'caller.c').write_text('int total(int,int,...);int main(void){return total(10,12,15,5);}')
        (d/'callee.c').write_text('#include <va.h>\n'+fn)
        cmd('-c','caller.c','-o','caller.o');cmd('-c','-Iinc','callee.c','-o','callee.o')
        cmd('--link','caller.o','callee.o','-o','linked');assert execute((d/'linked').read_bytes())==(42,b'')
        (d/'wrong.c').write_text('int total(int a,int b){return a+b;}');cmd('-c','wrong.c','-o','wrong.o');cmd('--link','caller.o','wrong.o','-o','wrong',ok=False);assert not (d/'wrong').exists()
        print('Variadic separate compilation and ABI-mismatch rejection: PASS')
        # Compare preprocessing token sequences, rather than irrelevant whitespace.
        lexer=re.compile(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[A-Za-z_][A-Za-z_0-9]*|\d[\w.]*|##|\.\.\.|<<|>>|<=|>=|==|!=|&&|\|\||\+\+|--|->|[^\s]')
        sources=[
            '#define X 42\nX\n', '#define f(x) x+x\nf(f(1))\n',
            '#define A B\n#define B A\nA B\n', '#define F(x) x\n#define A F\nA(A(3))\n',
            '#define CAT(a,b) a##b\n#define STR(x) #x\nCAT(abc,def) STR(a+b) STR(a + b)\n',
            '#define CAT(a,b) a##b\n#define X 3\n#define EXP(a,b) CAT(a,b)\nCAT(x,X) EXP(x,X) CAT(,x) CAT(x,)\n',
            '#define V(a,...) a,__VA_ARGS__\nV(x,y,z)\n',
            '#define X 1\n#if defined X\nyes\n#else\nno\n#endif\n#undef X\nX\n',
            '#define f(x) x\nf(1\n+2)\n', '#define STR(x) #x\nSTR(hello /*comment*/ world) STR("x\\n")\n',
            '#include "inc/a.h"\nA B\n', '#define X 4\\\n2\nX\n',
            '#define f(x) x x\n#define h f\nf(h)(2)\n', '#define f(x) x\n#define g f\ng(g)(2)\n',
        ]
        for s in sources:
            p.write_text(s);a=cmd('-E','t.c').stdout.decode();b=subprocess.run(['cc','-E','-P','-undef','-nostdinc','t.c'],cwd=d,capture_output=True,check=True).stdout.decode();assert lexer.findall(a)==lexer.findall(b),(s,a,b)
        rng=random.Random(0x4d434350);lines=[]
        for i in range(160):
            a=rng.randrange(2**64);op=rng.choice(['+','-','*','/','%','&','|','^','<<','>>','<','>','==','!=']);b=rng.randrange(1,64) if op in ('<<','>>') else rng.randrange(1,2**64)
            # GCC and MCC compare the same 64-bit conditional, not host Python arithmetic.
            lines.append(f'#if ({a}ULL {op} {b}ULL) & 1ULL\nodd{i}\n#else\neven{i}\n#endif\n')
        p.write_text(''.join(lines));a=cmd('-E','t.c').stdout.decode();b=subprocess.run(['cc','-E','-P','-undef','-nostdinc','t.c'],cwd=d,capture_output=True,check=True).stdout.decode();assert lexer.findall(a)==lexer.findall(b)
        print(f'GCC differential preprocessing: {len(sources)} macro streams + 160 seeded uint64 conditionals PASS')
        bad=[
            '#endif\n', '#if 1\nx\n', '#if 1\n#else\n#else\n#endif\n', '#if 1/0\n#endif\n', '#if 1ULL<<64\n#endif\n',
            '#if 18446744073709551616ULL\n#endif\n','#define F(a,a) a\n','#define F(a) #x\n','#define F(a) ##a\n',
            '#define F(a,b) a+b\nF(1)\n','#define F(a) a\nF(1\n','#define A 1\n#define A 2\n',
            '#include "missing.h"\n','#include "t.c"\n','#define C(a,b) a##b\nC(a,+)\n','/* missing',
            '#unknown x\n','#error stop\n','#define F(x) x x\n'+'F('*16+'x'+')'*16+'\n',
            '#define __LINE__ 1\n','#if defined()\n#endif\n','#if 1 +\n#endif\n',
            'int main(void){restrict int x;return 0;}','struct S{int a[];};int main(void){return 0;}',
            'struct S{int n;int a[];int x;};int main(void){return 0;}', 'union U{int n;int a[];};int main(void){return 0;}',
            'int a[2]={[2]=1};int main(void){return 0;}', 'int a[2]={[0]=1,[0]=2};int main(void){return 0;}',
            'struct S{int a;};struct S s={.bad=1};int main(void){return 0;}', 'int f(...);int main(void){return 0;}',
            'int f(int,...);int f(int x){return x;}int main(void){return 0;}', 'int f(int x,...){return x;}int main(void){return f();}',
            'int f(int x,...){return x;}int main(void){return f(1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17);}',
            'struct S{int a:0;};int main(void){return 0;}',
            'struct S{unsigned a:33;};int main(void){return 0;}',
            'struct S{int *a:3;};int main(void){return 0;}',
            'struct S{unsigned a:3;};int main(void){struct S s;return sizeof(s.a);}',
            'struct S{unsigned a:3;};int main(void){struct S s;int*p=&s.a;return 0;}',
            'struct S{const unsigned a:3;};int main(void){struct S s={1};s.a=2;return 0;}',
            'struct S{_Bool a:2;};int main(void){return 0;}',
        ]
        for i,s in enumerate(bad):
            p.write_text(s);out.unlink(missing_ok=True);cmd('t.c','-o','t.elf',ok=False);assert not out.exists(),i
        p.write_text('#define X 42\nX\n');cmd('-E','t.c','-o','pp.out');before=(d/'pp.out').read_bytes();cmd('-E','t.c','-o','pp.out',ok=False);assert (d/'pp.out').read_bytes()==before
        print(f'Invalid source/preprocessor/resource cases: {len(bad)} PASS; -E output protection PASS')
        # Mutation of actual directive streams, bounded and seeded.
        rng=random.Random(0x5050465a);parts=['#','##','(',')',',','"','\n','/*','\\\n','...','0','_','defined','#if','{','}']
        for i in range(220):
            s=rng.choice(sources);at=rng.randrange(len(s)+1);s=s[:at]+rng.choice(parts)+s[min(len(s),at+rng.randrange(5)):];p.write_text(s);out.unlink(missing_ok=True);r=cmd('-E','t.c','-o','t.elf',ok=None);assert out.exists()==(r.returncode==0)
        print(f'Seeded preprocessor mutation tests: 220 PASS; sanitizer={sanitize}')
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--sanitize',action='store_true');run(p.parse_args().sanitize)
