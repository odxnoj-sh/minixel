#include "u.h"

/* A bounded, single-pass C subset compiler for the MINIXEL i386 ABI. */
#define SOURCE_MAX 8192
#define IMAGE_MAX 16384
#define NAME_MAX 31
#define FUN_MAX 32
#define VAR_MAX 32
#define ARG_MAX 8
#define LOCAL_MAX 1024
#define LOOP_MAX 16
#define BREAK_MAX 64
#define BASE 0x40000000u
#define HEADER 84

enum { END=256, ID, NUM, STR, EQ, NE, LE, GE, AND, OR };
static char source[SOURCE_MAX+1];
static uchar image[IMAGE_MAX];
static int pos, begin, end, tok, ip=HEADER, depth, functions, variables, locals;
static uint value;
struct function { char name[NAME_MAX+1]; int addr, argc; };
struct variable { char name[NAME_MAX+1]; int offset, count; };
static struct function fn[FUN_MAX];
static struct variable var[VAR_MAX];
static struct loop {int cont,n,breaks[BREAK_MAX];} loops[LOOP_MAX];
static int loopdepth;

static void fail(const char *msg)
{
    int line=1;
    for(int i=0;i<begin;i++) if(source[i]=='\n') line++;
    put(2,"mcc: line "); number(2,line); put(2,": "); put(2,msg); put(2,"\n");
    exit(1);
}
static void enter(void){ if(++depth>64) fail("syntax nesting limit"); }
static void leave(void){ depth--; }
static int digit(int c){return c>='0'&&c<='9';}
static int hexdigit(int c){if(digit(c))return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;return -1;}
static int escape(int c){if(c=='n')return '\n';if(c=='r')return '\r';if(c=='t')return '\t';if(c=='0')return 0;if(c=='\\'||c=='\''||c=='"')return c;fail("unsupported escape");return 0;}
static int alpha(int c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';}
static int space(int c){return c==' '||c=='\t'||c=='\r'||c=='\n';}
static void next(void)
{
    for(;;){
        while(space(source[pos])) pos++;
        begin=pos;
        if(source[pos]=='/'&&source[pos+1]=='/'){
            while(source[pos]&&source[pos]!='\n')pos++;
        }else if(source[pos]=='/'&&source[pos+1]=='*'){
            pos+=2;
            while(source[pos]&&!(source[pos]=='*'&&source[pos+1]=='/'))pos++;
            if(!source[pos])fail("unterminated comment");
            pos+=2;
        }else break;
    }
    begin=pos; int c=(uchar)source[pos];
    if(!c){tok=END;end=pos;return;}
    pos++;
    if(alpha(c)){
        while(alpha(source[pos])||digit(source[pos]))pos++;
        if(pos-begin>NAME_MAX)fail("identifier too long");
        tok=ID;
    }else if(digit(c)){
        value=c-'0';
        int base=10;
        if(c=='0'&&(source[pos]=='x'||source[pos]=='X')){base=16;pos++;if(hexdigit(source[pos])<0)fail("invalid hex literal");}
        int d;
        while((d=hexdigit(source[pos]))>=0&&d<base){
            pos++;if(value>(2147483647u-(uint)d)/(uint)base)fail("integer literal out of range");value=value*base+d;
        }
        if(base==10&&c=='0'&&pos-begin>1)fail("octal literals not supported");
        if(alpha(source[pos]))fail("unsupported number literal");
        tok=NUM;
    }else if(c=='\''){
        c=(uchar)source[pos++];if(!c||c=='\n'||c=='\'')fail("invalid character literal");
        if(c=='\\'){c=(uchar)source[pos++];if(!c)fail("unterminated character literal");c=escape(c);}
        if(source[pos]!='\'')fail("expected closing quote");
        pos++;value=c;tok=NUM;
    }else if(c=='"'){
        while(source[pos]&&source[pos]!='"'){
            if(source[pos]=='\n')fail("newline in string");
            if(source[pos]=='\\'){
                pos++;
                if(!source[pos]||source[pos]=='\n')fail("unterminated string");
            }
            pos++;
        }
        if(!source[pos])fail("unterminated string");
        pos++;tok=STR;
    }else{
        int d=source[pos];tok=c;
        if(c=='='&&d=='=')tok=EQ;
        if(c=='!'&&d=='=')tok=NE;
        if(c=='<'&&d=='=')tok=LE;
        if(c=='>'&&d=='=')tok=GE;
        if(c=='&'&&d=='&')tok=AND;
        if(c=='|'&&d=='|')tok=OR;
        if(tok!=c)pos++;
        else if((c=='+'||c=='-')&&d==c)fail("increment/decrement not supported");
    }
    end=pos;
}
static int word(const char *s)
{
    int n=len(s);if(tok!=ID||end-begin!=n)return 0;
    for(int i=0;i<n;i++)if(source[begin+i]!=s[i])return 0;
    return 1;
}
static int accept(int t){if(tok!=t)return 0;next();return 1;}
static void need(int t){if(!accept(t))fail("unexpected token");}
static int keyword(const char *s){if(!word(s))return 0;next();return 1;}
static void name(char *s)
{
    if(tok!=ID||word("int")||word("void")||word("if")||word("else")||word("while")||word("return")||word("for")||word("break")||word("continue")||word("char")||word("static"))fail("expected identifier");
    int n=end-begin;for(int i=0;i<n;i++)s[i]=source[begin+i];s[n]=0;next();
}
static void byte(int n){if(ip>=IMAGE_MAX)fail("executable too large");image[ip++]=(uchar)n;}
static void set32(int p,uint n){for(int i=0;i<4;i++)image[p+i]=(uchar)(n>>(8*i));}
static void set16(int p,uint n){image[p]=(uchar)n;image[p+1]=(uchar)(n>>8);}
static void dword(uint n){for(int i=0;i<4;i++)byte(n>>(8*i));}
static void imm(int reg,uint n){byte(0xb8+reg);dword(n);}
static int jump(int cc){if(cc){byte(0x0f);byte(cc);}else byte(0xe9);int p=ip;dword(0);return p;}
static void patch(int p,int target){set32(p,(uint)(target-p-4));}
static void call(int target){byte(0xe8);dword((uint)(target-ip-4));}
static void test(void){byte(0x85);byte(0xc0);}
static void boolean(int cc){byte(0x0f);byte(cc);byte(0xc0);byte(0x0f);byte(0xb6);byte(0xc0);}
static void trap(void){byte(0xcd);byte(0x80);}
static void epilogue(void){byte(0xc9);byte(0xc3);}
static int findvar(const char *s){for(int i=0;i<variables;i++)if(eq(var[i].name,s))return i;return -1;}
static int findfn(const char *s){for(int i=0;i<functions;i++)if(eq(fn[i].name,s))return i;return -1;}
static void copyname(char *d,const char*s){while((*d++=*s++));}
static void addvar(const char*s,int offset){if(variables==VAR_MAX||findvar(s)>=0)fail("duplicate variable or variable limit");copyname(var[variables].name,s);var[variables].offset=offset;var[variables++].count=0;}
static void loadvar(int i){byte(0x8b);byte(0x85);dword(var[i].offset);}
static void storevar(int i){byte(0x89);byte(0x85);dword(var[i].offset);}
static void expr(void);
static void indexaddr(int v){
 if(v<0||!var[v].count)fail("expected local int array");
 need('[');expr();need(']');
 /* lea edx,[ebp+eax*4+disp32] */
 byte(0x8d);byte(0x94);byte(0x85);dword(var[v].offset);
}
static void puts_code(void)
{
    if(tok!=STR)fail("puts requires a string literal");
    int j=jump(0),p=ip;
    for(int i=begin+1;i<end-1;i++){
        int c=(uchar)source[i];
        if(c=='\\'){
            c=source[++i];
            if(c=='n')c='\n';else if(c=='t')c='\t';else if(c=='r')c='\r';
            else if(c!='\\'&&c!='"')fail("unsupported string escape");
        }
        byte(c);
    }
    byte('\n');int n=ip-p;patch(j,ip);next();need(')');
    imm(3,1);imm(1,BASE+p);imm(2,n);
    int again=ip;imm(0,WRITE);trap();test();int bad=jump(0x8e);
    byte(0x01);byte(0xc1); /* advance buffer */
    byte(0x29);byte(0xc2); /* remaining bytes */
    patch(jump(0x85),again);
    imm(0,0);int done=jump(0);patch(bad,ip);imm(0,0xffffffffu);patch(done,ip);
}
static void primary(void)
{
    if(tok==NUM){imm(0,value);next();return;}
    if(accept('(')){expr();need(')');return;}
    char s[NAME_MAX+1];name(s);
    if(!accept('(')){
        int v=findvar(s);if(v<0)fail("unknown variable");
        if(tok=='['){indexaddr(v);byte(0x8b);byte(0x02);return;}
        if(var[v].count)fail("array requires an index");
        loadvar(v);return;
    }
    if(findvar(s)>=0)fail("variable is not a function");
    if(eq(s,"puts")){puts_code();return;}
    if(eq(s,"putchar")){
        expr();need(')');byte(0x50); /* one byte on the stack */
        byte(0x89);byte(0xe1); /* mov ecx,esp */
        imm(0,WRITE);imm(3,1);imm(2,1);trap();
        byte(0x59); /* pop ecx */
        byte(0x83);byte(0xf8);byte(1);int bad=jump(0x85);
        byte(0x0f);byte(0xb6);byte(0xc1);int done=jump(0);
        patch(bad,ip);imm(0,0xffffffffu);patch(done,ip);return;
    }
    int f=findfn(s),n=0;
    if(f<0)fail("function must be defined before use");
    if(tok!=')')do{if(n==ARG_MAX)fail("too many arguments");expr();byte(0x50);n++;}while(accept(','));
    need(')');if(n!=fn[f].argc)fail("wrong number of arguments");
    call(fn[f].addr);
    if(n){byte(0x83);byte(0xc4);byte(n*4);}
}
static void unary(void)
{
    enter();
    if(accept('-')){unary();byte(0xf7);byte(0xd8);}
    else if(accept('+'))unary();
    else if(accept('!')){unary();test();boolean(0x94);}
    else if(accept('~')){unary();byte(0xf7);byte(0xd0);}
    else primary();
    leave();
}
static void binary(int op)
{
    byte(0x59); /* left operand in ecx, right in eax */
    if(op=='+'){byte(1);byte(0xc8);}
    else if(op=='-'){byte(0x29);byte(0xc1);byte(0x89);byte(0xc8);}
    else if(op=='&'||op=='|'||op=='^'){byte(op=='&'?0x21:op=='|'?0x09:0x31);byte(0xc8);}
    else if(op=='*'){byte(0x0f);byte(0xaf);byte(0xc1);}
    else if(op=='/'||op=='%'){
        byte(0x91);byte(0x99);byte(0xf7);byte(0xf9); /* xchg eax,ecx; cdq; idiv ecx */
        if(op=='%'){byte(0x89);byte(0xd0);}
    }else{
        byte(0x39);byte(0xc1); /* cmp ecx,eax */
        boolean(op==EQ?0x94:op==NE?0x95:op=='<'?0x9c:op==LE?0x9e:op=='>'?0x9f:0x9d);
    }
}
static void mul(void){unary();while(tok=='*'||tok=='/'||tok=='%'){int op=tok;next();byte(0x50);unary();binary(op);}}
static void add(void){mul();while(tok=='+'||tok=='-'){int op=tok;next();byte(0x50);mul();binary(op);}}
static void rel(void){add();while(tok=='<'||tok=='>'||tok==LE||tok==GE){int op=tok;next();byte(0x50);add();binary(op);}}
static void equal(void){rel();while(tok==EQ||tok==NE){int op=tok;next();byte(0x50);rel();binary(op);}}
static void band(void){equal();while(accept('&')){byte(0x50);equal();binary('&');}}
static void bxor(void){band();while(accept('^')){byte(0x50);band();binary('^');}}
static void bor(void){bxor();while(accept('|')){byte(0x50);bxor();binary('|');}}
static void land(void){bor();while(accept(AND)){test();int skip=jump(0x84);bor();test();boolean(0x95);int done=jump(0);patch(skip,ip);imm(0,0);patch(done,ip);}}
static void lor(void){land();while(accept(OR)){test();int skip=jump(0x85);land();test();boolean(0x95);int done=jump(0);patch(skip,ip);imm(0,1);patch(done,ip);}}
static void expr(void)
{
    enter();
    if(tok==ID){
        int p=begin;char s[NAME_MAX+1];name(s);
        if(accept('=')){
            int v=findvar(s);if(v<0||var[v].count)fail("invalid assignment target");expr();storevar(v);leave();return;
        }
        if(tok=='['){
            int level=0;do{if(tok=='[')level++;if(tok==']')level--;if(tok==END)fail("missing ]");next();}while(level);
            int assignment=tok=='=';pos=p;next();
            if(assignment){name(s);indexaddr(findvar(s));need('=');byte(0x52);expr();byte(0x5a);byte(0x89);byte(0x02);leave();return;}
        }
        pos=p;next();
    }
    lor();leave();
}
static void loopstart(int cont){if(loopdepth==LOOP_MAX)fail("loop nesting limit");loops[loopdepth++]=(struct loop){.cont=cont};}
static void loopend(void){struct loop *l=&loops[--loopdepth];for(int i=0;i<l->n;i++)patch(l->breaks[i],ip);}
static void stmt(void)
{
    enter();
    if(accept('{')){while(tok!='}'){if(tok==END)fail("missing }");stmt();}need('}');}
    else if(keyword("if")){
        need('(');expr();need(')');test();int no=jump(0x84);stmt();
        if(keyword("else")){int done=jump(0);patch(no,ip);stmt();patch(done,ip);}else patch(no,ip);
    }else if(keyword("while")){
        int again=ip;need('(');expr();need(')');test();int done=jump(0x84);loopstart(again);stmt();patch(jump(0),again);patch(done,ip);loopend();
    }else if(keyword("for")){
        need('(');if(tok!=';')expr();need(';');int cond=ip,done=0;
        if(tok!=';'){expr();test();done=jump(0x84);}need(';');
        int body=jump(0),step=ip;if(tok!=')')expr();need(')');patch(jump(0),cond);patch(body,ip);
        loopstart(step);stmt();patch(jump(0),step);if(done)patch(done,ip);loopend();
    }else if(keyword("break")){
        need(';');if(!loopdepth)fail("break outside loop");struct loop*l=&loops[loopdepth-1];if(l->n==BREAK_MAX)fail("too many breaks");l->breaks[l->n++]=jump(0);
    }else if(keyword("continue")){
        need(';');if(!loopdepth)fail("continue outside loop");patch(jump(0),loops[loopdepth-1].cont);
    }else if(keyword("return")){expr();need(';');epilogue();}
    else if(word("int"))fail("declare locals at the start of a function");
    else if(!accept(';')){expr();need(';');}
    leave();
}
static void function(void)
{
    if(!keyword("int"))fail("expected int function definition");
    char s[NAME_MAX+1];name(s);
    if(functions==FUN_MAX||findfn(s)>=0||eq(s,"puts")||eq(s,"putchar"))fail("duplicate function or function limit");
    int f=functions++;copyname(fn[f].name,s);fn[f].addr=ip;
    need('(');variables=locals=0;
    if(!keyword("void")&&tok!=')')do{
        if(!keyword("int"))fail("expected int parameter");
        if(variables==ARG_MAX)fail("too many parameters");
        name(s);addvar(s,0);
    }while(accept(','));
    need(')');fn[f].argc=variables;
    for(int i=0;i<variables;i++)var[i].offset=8+4*(variables-1-i);
    need('{');byte(0x55);byte(0x89);byte(0xe5);byte(0x81);byte(0xec);int alloc=ip;dword(0);
    while(keyword("int")){
        do{
            name(s);if(variables==VAR_MAX)fail("variable limit");
            int v=variables,n=1,array=0;
            if(accept('[')){if(tok!=NUM||!value||value>LOCAL_MAX)fail("invalid array length");n=value;array=n;next();need(']');}
            if(n>LOCAL_MAX-locals)fail("local stack limit");
            locals+=n;addvar(s,-4*locals);var[v].count=array;
            if(accept('=')){if(array)fail("array initializers not supported");expr();storevar(v);}
        }while(accept(','));need(';');
    }
    set32(alloc,4*locals);
    while(tok!='}'){if(tok==END)fail("missing }");stmt();}need('}');
    imm(0,0);epilogue();
}
static void elf(void)
{
    next();while(tok!=END)function();
    int f=findfn("main");if(f<0||fn[f].argc)fail("expected int main(void)");
    int entry=ip;call(fn[f].addr);byte(0x89);byte(0xc3);imm(0,EXIT);trap();byte(0x0f);byte(0x0b);
    image[0]=0x7f;image[1]='E';image[2]='L';image[3]='F';image[4]=1;image[5]=1;image[6]=1;
    set16(16,2);set16(18,3);set32(20,1);set32(24,BASE+entry);set32(28,52);
    set16(40,52);set16(42,32);set16(44,1);
    set32(52,1);set32(60,BASE);set32(64,BASE);set32(68,ip);set32(72,ip);set32(76,5);set32(80,4096);
}
int main(int ac,char **av)
{
    if(ac==2&&eq(av[1],"--version")){put(1,"mcc 0.2 (MINIXEL i386)\n");return 0;}
    if(ac!=2&&!(ac==4&&eq(av[2],"-o"))){put(2,"usage: mcc source.c [-o output]\n");return 2;}
    const char *out=ac==4?av[3]:"a.out";struct stat st;
    if(stat(av[1],&st)<0||st.type!=REG||st.size<0||st.size>SOURCE_MAX){put(2,"mcc: source must be a regular file of at most 8192 bytes\n");return 1;}
    int f=open(av[1],RD),n=0,r=0;
    if(f<0){put(2,"mcc: cannot open source\n");return 1;}
    while(n<=SOURCE_MAX&&(r=read(f,source+n,SOURCE_MAX+1-n))>0)n+=r;
    close(f);if(n>SOURCE_MAX||r<0){put(2,"mcc: cannot read source\n");return 1;}
    for(int i=0;i<n;i++)if(!source[i]){put(2,"mcc: NUL byte in source\n");return 1;}
    source[n]=0;elf();
    if(stat(out,&st)==0){put(2,"mcc: output already exists\n");return 1;}
    f=open(out,WR|CREATE|EXCL);if(f<0){put(2,"mcc: cannot create output\n");return 1;}
    r=send(f,image,ip);close(f);
    if(r<0||S(CHMOD,out,0755,0)<0){S(UNLINK,out,0,0);put(2,"mcc: cannot write executable\n");return 1;}
    return 0;
}
