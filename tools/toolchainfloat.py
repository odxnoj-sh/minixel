#!/usr/bin/env python3
"""Host differential test of actual libc conversion/formatting C implementations.
Not target machine code or an independent test of MCC's x87 ABI.
"""
import ctypes as C, random, struct, subprocess, tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent

def main():
    with tempfile.TemporaryDirectory(prefix='mccfloat-') as tmp:
        d=Path(tmp);(d/'errno.c').write_text('int mx_errno;\n')
        so=d/'parse.so'
        subprocess.run(['cc','-shared','-fPIC','-O2','-fno-builtin','-I',str(ROOT/'libc/include'),'-Dstrtod=mx_strtod','-Dstrtof=mx_strtof','-Datof=mx_atof','-Derrno=mx_errno',str(ROOT/'libc/src/strtod.c'),str(d/'errno.c'),'-o',str(so)],check=True)
        lib=C.CDLL(str(so));host=C.CDLL(None)
        for l,prefix in [(lib,'mx_'),(host,'')]:
            for name,t in [('strtod',C.c_double),('strtof',C.c_float)]:
                f=getattr(l,prefix+name);f.argtypes=[C.c_char_p,C.POINTER(C.c_char_p)];f.restype=t
        rng=random.Random(0x4d5843)
        inputs=['0','-0','  +1.25x','-0x1p-1074','0x1p-1075','0x1.00000000000008p0','0x1.000000000000081p0','1.7976931348623157e308','1.7976931348623159e308','2.2250738585072014e-308','4.9406564584124654e-324','1e-999999999','1e999999999','0x','0x.','1e+','0x1p',' .','1.000000059604644775390625','1.000000059604644775390626','1'+'0'*900+'1e-901','1.00000000000000011102230246251565404236316680908203125'+'0'*850+'1','0.'+'0'*900+'1e902']
        for _ in range(350):
            ds=''.join(str(rng.randrange(10)) for _ in range(rng.randrange(1,90)));k=rng.randrange(len(ds)+1);inputs.append(rng.choice(['','-'])+ds[:k]+'.'+ds[k:]+'e'+str(rng.randrange(-380,340))+'!')
        for _ in range(100):
            ds=''.join(rng.choice('0123456789abcdef') for _ in range(rng.randrange(1,50)));k=rng.randrange(len(ds)+1);inputs.append('0x'+ds[:k]+'.'+ds[k:]+'p'+str(rng.randrange(-1200,1100)))
        for s in inputs:
            b=s.encode();
            for name,t in [('strtod','d'),('strtof','f')]:
                e=C.c_char_p();h=C.c_char_p();a=getattr(lib,'mx_'+name)(b,C.byref(e));z=getattr(host,name)(b,C.byref(h));assert (struct.pack('<'+t,a),e.value)==(struct.pack('<'+t,z),h.value),(name,s,a,z,e.value,h.value)
        print(len(inputs)*2,'decimal/hex strtod and strtof bit-pattern/end-pointer comparisons PASS')
        # Compile the same conversion, rounding and output functions, omitting
        # MCC's custom va_list API. Exercise actual fpformat directly.
        s=(ROOT/'libc/src/format.c').read_text();s=s[:s.index('static int format(')]
        s+='\nint mx_fp(char*b,unsigned n,double x,int c,int left,int zero,int plus,int space,int alt,int width,int prec){struct sink s={b,n,0,0,0};fpformat(&s,x,c,left,zero,plus,space,alt,width,prec);if(n)b[(unsigned)s.n<n?(unsigned)s.n:n-1]=0;return s.bad?-1:s.n;}\n'
        (d/'fmt.c').write_text(s);subprocess.run(['cc','-shared','-fPIC','-O2',str(d/'fmt.c'),'-o',str(d/'fmt.so')],check=True)
        f=C.CDLL(str(d/'fmt.so')).mx_fp;f.argtypes=[C.c_char_p,C.c_uint,C.c_double]+[C.c_int]*8;f.restype=C.c_int
        host.snprintf.restype=C.c_int
        values=[0.,-0.,2.5,3.5,9.999,0.1,1e-300,5e-324,1.7976931348623157e308,float('inf'),-float('inf'),float('nan')]
        for _ in range(300):values.append(struct.unpack('<d',rng.getrandbits(64).to_bytes(8,'little'))[0])
        for i,x in enumerate(values):
            for c in 'fegFEG':
                left,zero,plus,space,alt=[rng.randrange(2) for _ in range(5)];width=rng.randrange(30);prec=rng.choice([0,1,2,6,17,30]);flags=''.join(k for k,v in zip('-0+ #',(left,zero,plus,space,alt)) if v);fmt=f'%{flags}{width}.{prec}{c}'
                a=C.create_string_buffer(1000);b=C.create_string_buffer(1000)
                n=f(a,1000,x,ord(c),left,zero,plus,space,alt,width,prec);m=host.snprintf(b,C.c_size_t(1000),fmt.encode(),C.c_double(x));assert (n,a.value)==(m,b.value),(x,fmt,a.value,b.value,n,m)
        print(len(values)*6,'printf f/e/g byte and length comparisons PASS (host C)')
if __name__=='__main__':main()
