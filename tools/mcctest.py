"""Native compiler integration checks, executed in a MINIXEL guest."""

def compiler(g, expect, includes):
    includes(g.cmd('mcc --version'), 'mcc 0.1')
    lines = [
        'int fact(int n){if(n<=1)return 1;return n*fact(n-1);}',
        'int sub(int a,int b){return a-b;}',
        'int main(void){int i=0,sum=0;puts("hello from mcc");',
        'while(i<5){putchar(65+i);sum=sum+i;i=i+1;}putchar(10);',
        'if(sum==10&&fact(5)==120&&sub(20,7)==13&&-17/5==-3&&',
        '-17%5==-2&&!(0&&putchar(88))&&(1||putchar(89)))return 42;',
        'else return 99;}',
    ]
    for i, line in enumerate(lines):
        expect(g.cmd("echo '" + line + "' " + ('>>' if i else '>') + '/tmp/mcc-demo.c'), '')
    expect(g.cmd('mcc /tmp/mcc-demo.c -o /tmp/mcc-demo; echo $?'), '0\n')
    expect(g.cmd('/tmp/mcc-demo; echo $?'), 'hello from mcc\nABCDE\n42\n')
    expect(g.cmd('mcc /tmp/mcc-demo.c -o /tmp/mcc-demo; echo $?'), 'mcc: output already exists\n1\n')
    expect(g.cmd('/tmp/mcc-demo; echo $?'), 'hello from mcc\nABCDE\n42\n')
    expect(g.cmd("echo 'int main(void){return missing;}' >/tmp/mcc-bad.c"), '')
    includes(g.cmd('mcc /tmp/mcc-bad.c -o /tmp/mcc-bad; echo $?'), 'mcc: line 1:', '1\n')
    expect(g.cmd('test -e /tmp/mcc-bad; echo $?'), '1\n')
    expect(g.cmd('rm /tmp/mcc-demo.c /tmp/mcc-demo /tmp/mcc-bad.c'), '')
