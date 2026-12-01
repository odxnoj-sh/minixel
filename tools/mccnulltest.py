import subprocess,tempfile
from mxlibc import compiler
from pathlib import Path
from mccemu import execute
valid=[
'int main(void){int (*f)(int) = ((void*)0); return f == ((void*)0) ? 42 : 1;}',
'int f(int x){return x+2;} int main(void){int (*p)(int)=f; p=(void*)0; return p==0?42:1;}',
'int f(int x){return x+2;} int main(void){int (*p)(int)=1?f:((void*)0); return p(40);}',
'int f(int x){return x+2;} int main(void){int (*p)(int)=0?((void*)0):f; return p(40);}',
'int test(int (*f)(int)){return f==((void*)0)?42:1;} int main(void){return test((void*)0);}',
'int (*f(void))(int){return (void*)0;} int main(void){return f()==(void*)0?42:1;}',
'int main(void){int x=0; int *p=(void*)0; int *q=x?p:(void*)0; return q==0?42:1;}',
'int main(void){int (*p)(int)=(int)0; return p==0?42:1;}',
'int main(void){int (*p)(int)=(void*)0ULL; return p==(void*)0?42:1;}',
]
invalid=[
'int main(void){void *v=0; int (*p)(int)=v;return 0;}',
'int main(void){int (*p)(int)=(void*)1;return 0;}',
'int main(void){int (*p)(int)=0.0;return 0;}',
'int main(void){int (*p)(int)=(int*)0;return 0;}',
'int main(void){int z=0; int (*p)(int)=(void*)z;return 0;}',
'int main(void){int (*p)(int)=0; void *v=0;return p==v;}',
]
with tempfile.TemporaryDirectory() as d:
 d=Path(d);mcc=compiler(d/'host')
 for i,s in enumerate(valid+invalid):
  src=d/f't{i}.c';o=d/f't{i}';src.write_text(s+'\n');r=subprocess.run([str(mcc),str(src),'-o',str(o)],capture_output=True)
  if i<len(valid):
   assert r.returncode==0,(s,r.stderr);assert execute(o.read_bytes())[0]==42,(s,execute(o.read_bytes()))
  else:assert r.returncode!=0 and not o.exists(),(s,r.stderr)
print(f'{len(valid)} valid / {len(invalid)} invalid null-pointer tests PASS')
