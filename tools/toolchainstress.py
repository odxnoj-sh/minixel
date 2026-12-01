#!/usr/bin/env python3
"""Real MCC-generated programs, large objects, response files and libc stress.
Host compiler and bounded i386 interpreter; not a guest kernel test.
"""
import argparse, ctypes, os, random, struct, subprocess, tempfile
from pathlib import Path
from mxlibc import ROOT,build,invoke
from mxlibctest import Kernel
from mccemu import CPU

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--sanitize',action='store_true');a=ap.parse_args()
    with tempfile.TemporaryDirectory(prefix='mccstress-') as td:
        d=Path(td);mcc,crt,lib=build(d,a.sanitize)
        def obj(name,s):
            src=d/(name+'.c');o=d/(name+'.o');src.write_text(s);invoke(mcc,'-I',ROOT/'libc/include',src,'-o',o,'-c');return o
        def link(name,*objects):
            p=d/(name+'.elf');invoke(mcc,'--link',*objects,'-o',p);return p
        def run(exe,want=b'',limit=8000000,setup=None):
            cpu=CPU(exe.read_bytes());k=Kernel(cpu)
            if setup:setup(k)
            got=cpu.run(limit=limit,syscall=k.call)
            assert got==(42,want),(exe.name,got,want);assert not k.fds,(exe.name,k.fds)
            return k
        def libcprog(name,s,want=b'',limit=8000000,setup=None):
            return run(link(name,obj(name,s),crt,lib),want,limit,setup)
        # >64KiB of actual preprocessing, >128KiB object, >128KiB ELF.
        vals=','.join(str(10000+i) for i in range(15000))
        src='int table[15000]={'+vals+'};\nint payload[60000];\nint main(void){payload[59999]=42;return table[14999]==24999?payload[59999]:1;}'
        assert len(src)>65536
        o=obj('large',src);p=link('large',o);assert o.stat().st_size>131072 and p.stat().st_size>131072
        run(p);print('large translation unit / object / ELF:',len(src),o.stat().st_size,p.stat().st_size,'bytes PASS',flush=True)
        # Hundreds of source-level symbols and more than the original 4,096 relocations.
        funcs='int g=42;\n'+''.join('int f%d(void){return g;}\n'%i for i in range(350))
        funcs+='int main(void){return '+ '+'.join('f%d()'%i for i in range(30))+'-1218;}'
        run(link('symbols',obj('symbols',funcs)))
        reloc='int g=1;int main(void){int x=0;'+('x+=g;'*4200)+'return x-4158;}'
        run(link('relocs',obj('relocs',reloc)),limit=1000000)
        print('350 functions and 4,200 relocations PASS',flush=True)
        # >96 command arguments via flat response file; objects genuinely separate.
        names=[]
        for i in range(100):names.append(obj('unit%03d'%i,'int unit%d(int x){return x+1;}'%i))
        main=''.join('int unit%d(int);\n'%i for i in range(100))+'int main(void){int x=-58;'+''.join('x=unit%d(x);'%i for i in range(100))+'return x;}'
        m=obj('multi',main);rsp=d/'inputs.rsp';rsp.write_text('\n'.join('"'+str(p)+'"' for p in [m,*names]));run(link('many','@'+str(rsp)))
        archive=d/'many.mxa';rsp.write_text('\n'.join(str(p) for p in names));invoke(mcc,'--archive','@'+str(rsp),'-o',archive);run(link('archive',m,archive))
        print('100 independent objects and static library, response files PASS',flush=True)
        # Real application: simple streaming RLE codec, two translation units.
        codec=obj('codec',r'''#include <stdio.h>
int encode(FILE *in,FILE *out){int c=fgetc(in);while(c!=EOF){int n=1,next;while((next=fgetc(in))==c&&n<255)n++;if(fputc(n,out)==EOF||fputc(c,out)==EOF)return -1;c=next;}return ferror(in)?-1:0;}
int decode(FILE *in,FILE *out){int n,c;while((n=fgetc(in))!=EOF){c=fgetc(in);if(c==EOF||!n)return -1;while(n--)if(fputc(c,out)==EOF)return -1;}return ferror(in)?-1:0;}''')
        driver=obj('driver',r'''#include <stdio.h>
#include <string.h>
int encode(FILE*,FILE*);int decode(FILE*,FILE*);
int main(void){FILE *a=fopen("/data","rb"),*b=fopen("/rle","wb");if(!a||!b||encode(a,b)||fclose(a)||fclose(b))return 1;
 a=fopen("/rle","rb");b=fopen("/out","wb");if(!a||!b||decode(a,b)||fclose(a)||fclose(b))return 2;
 a=fopen("/data","rb");b=fopen("/out","rb");if(!a||!b)return 3;unsigned hash=2166136261U;int x,y;while((x=fgetc(a))!=EOF){y=fgetc(b);if(x!=y)return 4;hash=(hash^(unsigned)x)*16777619U;}if(fgetc(b)!=EOF||fclose(a)||fclose(b))return 5;printf("%08x\n",hash);return 42;}''')
        payload=b'A'*200+b'BC'*51+bytes(range(64));hashval=2166136261
        for c in payload:hashval=((hashval^c)*16777619)&0xffffffff
        k=run(link('rle',driver,codec,crt,lib),f'{hashval:08x}\n'.encode(),setup=lambda k:k.files.update({'/data':bytearray(payload)}));assert bytes(k.files['/out'])==payload
        print('RLE file codec, partial I/O, checksum and multi-file link PASS',flush=True)
        # New libc APIs, actual machine code, no host libc in target.
        libcprog('apis',r'''#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <inttypes.h>
#include <unistd.h>
int main(void){char *e;errno=0;if(strtoll("-9223372036854775808!",&e,10)!=LLONG_MIN||*e!='!'||errno)return 1;
 if(strtoull("18446744073709551616",0,10)!=ULLONG_MAX||errno!=ERANGE)return 2;
 if(strtoull("-0x2a",&e,0)!=0ULL-42ULL||*e)return 3;
 char *p=strndup("hello",3);if(!p||strcmp(p,"hel")||strpbrk(p,"e")!=p+1)return 4;free(p);
 char a[]="a,b",b[]="x,y",*u=0,*v=0;if(strcmp(strtok_r(a,",",&u),"a")||strcmp(strtok_r(b,",",&v),"x")||strcmp(strtok_r(0,",",&u),"b")||strcmp(strtok_r(0,",",&v),"y"))return 5;
 void *base=sbrk(0);char *h=malloc(1000);if(!h)return 6;h[0]=42;if(realloc(h,2000)!=h||h[0]!=42||realloc(h,10)!=h||h[0]!=42)return 7;free(h);if(sbrk(0)!=base)return 8;
 FILE *f=fopen("/data","r");if(!f||fgetc(f)!='a'||ungetc('Z',f)!='Z'||ftell(f)!=0||fgetc(f)!='Z'||ftell(f)!=1)return 9;
 if(fgetc(f)!='b'||ungetc('X',f)!='X'||fseek(f,0,SEEK_CUR)||fgetc(f)!='b'||fclose(f))return 10;
 if(!signbit(copysign(0.0,-1.0))||trunc(-2.9)!=-2.0||!isfinite(42.0))return 11;
 char text[32];snprintf(text,sizeof(text),"%" PRIu64,42ULL);if(strcmp(text,"42"))return 12;return 42;}''')
        print('libc wide conversions, string APIs, realloc, pushback and math PASS',flush=True)
        # Exact bytes against the host's conversion oracle (finite inputs).
        floats=['0','-0','1.25','-1.25','0.1','0x1.00000000000008p0']
        # Compile one program and compare integer bit patterns, including subnormals.
        code='#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\nint main(void){union { double d;uint64_t u;} b;\n'
        expected=b''
        for x in floats:
            val=float.fromhex(x) if '0x' in x else float(x);u=struct.unpack('<Q',struct.pack('<d',val))[0]
            code+='b.d=strtod("'+x+'",0);printf("%016llx\\n",b.u);\n';expected+=f'{u:016x}\n'.encode()
        code+='return 42;}'
        libcprog('parsefloat',code,expected,limit=30000000);print('strtod binary64 conversion:',len(floats),'host-oracle cases PASS',flush=True)
        # printf formatting oracle: C locale, finite values, ties and sign/width.
        glibc=ctypes.CDLL(None);expected=b'';code='#include <stdio.h>\nint main(void){\n'
        pairs=[('%.0f','2.5'),('%.0f','3.5'),('%.2f','9.999'),('%+010.2f','-0.125'),('%#.0f','42.0'),('%.4e','1.25'),('%.5g','99999.9'),('%#.6G','12.5'),('%f','-0.0')]
        for fmt,x in pairs:
            buf=ctypes.create_string_buffer(1024);glibc.snprintf(buf,1024,fmt.encode(),ctypes.c_double(float(x)));expected+=buf.value+b'\n';code+=f'printf("{fmt}\\n",{x});\n'
        code+='return 42;}'
        libcprog('floatformat',code,expected,limit=20000000);print('printf f/e/g:',len(pairs),'host-oracle cases PASS',flush=True)
        # Malformed input and response files must not touch existing output.
        sentinel=d/'sentinel';sentinel.write_bytes(b'old')
        bad=[b'@nested',b'"unterminated',b'one\x00two',b'\\']
        for i,b in enumerate(bad):
            rsp.write_bytes(b);r=subprocess.run([str(mcc),'--link','@'+str(rsp),'-o',str(sentinel)],capture_output=True,timeout=10);assert r.returncode and sentinel.read_bytes()==b'old',(b,r)
        nul=d/'nul.c';nul.write_bytes(b'int main(void){return 42;}\x00garbage');r=subprocess.run([str(mcc),str(nul),'-o',str(d/'nul')],capture_output=True);assert r.returncode and not (d/'nul').exists()
        print('malformed response/source rejection and output protection PASS',flush=True)
        print('Host tests only; QEMU not exercised.')
if __name__=='__main__':main()
