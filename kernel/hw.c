#include "k.h"
void *memset(void *s, int c, uint n)
{
 void *d=s;uint words=n/4,tail=n%4,v=(uint)(uchar)c*0x01010101u;
 asm volatile("cld;rep stosl":"+D"(d),"+c"(words):"a"(v):"memory");
 asm volatile("rep stosb":"+D"(d),"+c"(tail):"a"(v):"memory");return s;
}
void *memcpy(void *s, const void *v, uint n)
{
 void *d=s;const void *q=v;uint words=n/4,tail=n%4;
 asm volatile("cld;rep movsl":"+D"(d),"+S"(q),"+c"(words)::"memory");
 asm volatile("rep movsb":"+D"(d),"+S"(q),"+c"(tail)::"memory");return s;
}

int memcmp(const void *a, const void *b, uint n)
{
    const uchar *x=a, *y=b;
    while(n--){if(*x!=*y)return *x-*y;x++;y++;}
    return 0;
}

int len(const char *s)
{
	int n = 0;
	while (s[n])
		n++;
	return n;
}

int eq(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a == *b;
}

void copy(char *d, const char *s, int n)
{
	if (n <= 0)
		return;
	while (n > 1 && *s)
		*d++ = *s++, n--;
	*d = 0;
}

static int pos;
int serial_available, kbd_available;
static volatile ushort *screen = (void *)0xb8000;
static void screenput(int c)
{
	if (c == 12) {
		for (int i = 0; i < 2000; i++)
			screen[i] = 0x720;
		pos = 0;
		return;
	}
	if (c == '\n')
		pos += 80 - pos % 80;
	else if (c == '\r')
		pos -= pos % 80;
	else if (c == 8) {
		if (pos)
			pos--;
	} else
		screen[pos++] = 0x700 | (uchar)c;
	if (pos >= 2000) {
		for (int i = 0; i < 1920; i++)
			screen[i] = screen[i + 80];
		for (int i = 1920; i < 2000; i++)
			screen[i] = 0x720;
		pos = 1920;
	}
	out(0x3d4, 14);
	out(0x3d5, pos >> 8);
	out(0x3d4, 15);
	out(0x3d5, pos);
}
void vgaconsole(int c)
{
	screenput(c);
}
/* A missing or wedged UART must never stall the kernel. */
static void serialput(int c)
{
	if (!serial_available)
		return;
	for (int i = 0; i < 100000; i++)
		if (in(0x3fd) & 32) {
			out(0x3f8, c);
			return;
		}
	serial_available = 0;
}
void console(int c, int serialonly)
{
 if(graphics)serialonly=1;
 if(c==12&&!serialonly){screenput(12);const char*s="\033[2J\033[H";while(*s)console(*s++,1);c='\r';}

	if (c == '\n')
		serialput('\r');
	serialput(c);
	if (serialonly)
		return;
	screenput(c);
}

static int panicking;
static void haltpanic(void) __attribute__((noreturn));
static void haltpanic(void)
{
	for (;;)
		asm volatile ("cli; hlt":::"memory");
}
static void emergency(const char *s, int video)
{
	/* Bounded even if the diagnostic string itself is damaged. */
	for (int i = 0; i < 240 && s[i]; i++) {
		if (video)
			screenput((uchar)s[i]);
		else {
			if (s[i] == '\n')
				serialput('\r');
			serialput((uchar)s[i]);
		}
	}
}
static const char kitty[] =
    "    .----------------.\n"
    "   (  Kernel panic!   )\n"
    "    '--------.-------'\n"
    "            /\n"
    "     /\\_/\\\n"
    "    ( o.o ) !!\n"
    "    / > < \\\n"
    "   (       )__\n"
    "    `-----'---'\n\n";
static void panicout(const char *s, const struct frame *f, int video)
{
	char detail[180];
	struct buf b = { detail, 0, sizeof(detail) - 1 };
	emergency(kitty, video);
	emergency("Reason: ", video);
	emergency(s, video);
	emergency("\n", video);
	if (f) {
		field(&b, "vector", f->vector);
		field(&b, "eip", f->eip);
		field(&b, "error", f->error);
		field(&b, "eflags", f->flags);
		if (f->vector == 14) {
			uint cr2;
			asm volatile ("mov %%cr2,%0":"=r"(cr2));
			field(&b, "fault_address", cr2);
		}
	}
	field(&b, "ticks", ticks);
	detail[b.n] = 0;
	emergency(detail, video);
	emergency("\nSystem halted.\n", video);
}
static void fatal(const char *s, const struct frame *f) __attribute__((noreturn));
static void fatal(const char *s, const struct frame *f)
{
	asm volatile ("cli":::"memory");
	if (panicking++) {
		emergency("Recursive kernel panic\n", 0);
		haltpanic();
	}
	/* Serial first: VGA restoration can itself fail on damaged hardware. */
	panicout(s, f, 0);
	if (graphics)
		displayclose();
	screenput(12);
	panicout(s, f, 1);
	haltpanic();
}
void panic(const char *s)
{
	fatal(s, 0);
}
void panictrap(const struct frame *f)
{
	fatal("Unexpected kernel exception", f);
}
static unsigned long long gdt[] =
    { 0, 0xcf9a000000ffffULL, 0xcf92000000ffffULL, 0xcffa000000ffffULL, 0xcff2000000ffffULL, 0 };
static uint tss[26];
struct desc {
	ushort limit;
	uint addr;
} __attribute__((packed));
static struct {
	ushort lo, cs;
	uchar zero, attr;
	ushort hi;
} idt[256];
extern uint vectors[];
void kstack(uint a)
{
	tss[1] = a;
}

char cpu[16];
uint signature;
static int kbdwait(void)
{
	for (int i = 0; i < 100000; i++) {
		int s = in(0x64);
		if (s == 0xff)
			return -1;
		if (!(s & 2))
			return 0;
	}
	return -1;
}

static int kbdbyte(void)
{
	for (int i = 0; i < 100000; i++)
		if (in(0x64) & 1)
			return in(0x60);
	return -1;
}

static int keyboard(void)
{
	if (kbdwait() < 0)
		return -1;
	out(0x64, 0xad);
	for (int i = 0; i < 32 && (in(0x64) & 1); i++)
		in(0x60);
	if (kbdwait() < 0)
		return -1;
	out(0x64, 0x20);
	int cfg = kbdbyte();
	if (cfg < 0 || cfg == 0xff)
		return -1;
	if (kbdwait() < 0)
		return -1;
	out(0x64, 0x60);
	if (kbdwait() < 0)
		return -1;
	out(0x60, (cfg | 0x41) & ~0x10);
	if (kbdwait() < 0)
		return -1;
	out(0x64, 0xae);
	if (kbdwait() < 0)
		return -1;
	out(0x60, 0xf4);
	if (kbdbyte() != 0xfa)
		return -1;
	return 0;
}

int hasmouse;
static int super;
#define MOUSEQ 128u
static struct mouse_event mouseq[MOUSEQ];static unsigned mr,mw;
static int mousecmd(int c){if(kbdwait()<0)return 0;out(0x64,0xd4);if(kbdwait()<0)return 0;out(0x60,c);return kbdbyte()==0xfa;}
static void mouseinit(void){
 if(!kbd_available)return;
 if(kbdwait()<0)return;out(0x64,0xa8);if(kbdwait()<0)return;out(0x64,0x20);int cfg=kbdbyte();if(cfg<0)return;
 if(kbdwait()<0)return;out(0x64,0x60);if(kbdwait()<0)return;out(0x60,(cfg|2)&~32);
 if(!mousecmd(0xf6))return;
 /* Optional 200 Hz reporting; unsupported rates retain device defaults. */
 if(mousecmd(0xf3))mousecmd(200);
 hasmouse=mousecmd(0xf4);
}
static int compatible(int a,int b){return !a||!b||((a<0)==(b<0));}
static int mergeable(struct mouse_event a,struct mouse_event b){
 return a.buttons==b.buttons&&compatible(a.dx,b.dx)&&compatible(a.dy,b.dy)
  &&a.dx+b.dx>=-4096&&a.dx+b.dx<=4096&&a.dy+b.dy>=-4096&&a.dy+b.dy<=4096;
}
static void mousepush(struct mouse_event e){
 /* Never add opposing motion: clipping at the screen edge makes that lossy.
  * Keep transitions distinct, and coalesce only short same-direction bursts. */
 if(mr!=mw){struct mouse_event *last=&mouseq[(mw-1)%MOUSEQ];
  if(mergeable(*last,e)){last->dx+=e.dx;last->dy+=e.dy;return;}}
 if(mw-mr==MOUSEQ){
  unsigned i=mr;
  while(i+1!=mw&&mouseq[i%MOUSEQ].buttons!=mouseq[(i+1)%MOUSEQ].buttons)i++;
  if(i+1!=mw){
   /* Drop stale motion, not the only record of a button transition. */
   for(unsigned j=i;j+1!=mw;j++)mouseq[j%MOUSEQ]=mouseq[(j+1)%MOUSEQ];mw--;
  }else mr++;
 }
 mouseq[mw++%MOUSEQ]=e;
}
static uchar packet[3];static int packetcount;static uint packettime;
static void mousebyte(int b){
 if(packetcount&&(uint)(ticks-packettime)>10)packetcount=0;
 if(!packetcount&&!(b&8))return;
 packettime=ticks;packet[packetcount++]=b;if(packetcount!=3)return;packetcount=0;
 int x=packet[1]-(packet[0]&16?256:0),y=packet[2]-(packet[0]&32?256:0);
 if(packet[0]&64)x=packet[0]&16?-255:255;
 if(packet[0]&128)y=packet[0]&32?-255:255;
 mousepush((struct mouse_event){x,-y,(packet[0]&7)|(super?MOUSE_SUPER:0)});
}
int mouseread(void*d,uint n){
 if(n<sizeof(struct mouse_event))return -1;if(mr==mw)return retry();
 uint done=0;while(mr!=mw&&n-done>=sizeof(struct mouse_event)){
  memcpy((char*)d+done,&mouseq[mr++%MOUSEQ],sizeof(struct mouse_event));done+=sizeof(struct mouse_event);
 }return done;
}
void hw(void)
{
	out(0x3f9, 0);
	out(0x3fb, 128);
	out(0x3f8, 1);
	out(0x3f9, 0);
	out(0x3fb, 3);
	out(0x3fa, 0xc7);
	out(0x3fc, 11);
	out(0x3ff, 0x5a);
	serial_available = in(0x3ff) == 0x5a;
	kbd_available = in(0x64) != 0xff;
	if (kbd_available && keyboard() < 0)
		kbd_available = 0;
	if (kbd_available)
		mouseinit();
	for (int i = 0; i < 2000; i++)
		screen[i] = 0x720;
	uint a = (uint)tss;
	uint *g = (void *)&gdt[5];
	g[0] = 103 | (a << 16);
	g[1] = (a & 0xff000000) | 0x8900 | ((a >> 16) & 255);
	tss[2] = 16;
	tss[25] = 104 << 16;
	struct desc gd = { sizeof(gdt) - 1, (uint)gdt }, id = { sizeof(idt) - 1, (uint)idt };
	asm volatile ("lgdt %0; ltr %%ax"::"m" (gd), "a"(40):"memory");
	for (int i = 0; i < 256; i++) {
		a = vectors[i];
		idt[i].lo = a;
		idt[i].hi = a >> 16;
		idt[i].cs = 8;
		idt[i].attr = i == 128 ? 0xee : 0x8e;
	}
	asm volatile ("lidt %0"::"m" (id));
	out(0x20, 17);
	out(0xa0, 17);
	out(0x21, 32);
	out(0xa1, 40);
	out(0x21, 4);
	out(0xa1, 2);
	out(0x21, 1);
	out(0xa1, 1);
	out(0x21,hasmouse?0xf8:0xfc);
	out(0xa1,hasmouse?0xef:255);
	out(0x43, 0x36);
	out(0x40, 11932 & 255);
	out(0x40, 11932 >> 8);
	uint b, c, d;
	asm volatile ("cpuid":"=a" (a), "=b"(b), "=c"(c), "=d"(d):"a"(0));
	memcpy(cpu, &b, 4);
	memcpy(cpu + 4, &d, 4);
	memcpy(cpu + 8, &c, 4);
	asm volatile ("cpuid":"=a" (signature), "=b"(b), "=c"(c), "=d"(d):"a"(1));
	if (!(d & 1))
		panic("i686 FPU unavailable");
	fpinit(d);
}

static uchar keys[128];
static uint kr, kw;
static int shift,ctrl,extended;
static uchar wmheld[128],extheld[128];
static int wmkey(int c,int shifted){
	int n=-1;
	if(c>='a'&&c<='z')n=c-'a';else if(c>='0'&&c<='9')n=26+c-'0';else if(c=='\n')n=36;
	return n<0?0:KEY_WM_BIND_BASE+n+(shifted?37:0);
}
static void keypush(int c)
{
	if (kw - kr < 128)
		keys[kw++ % 128] = (uchar)c;
}
static void keybyte(int k)
{
	static const char normal[] =
	    "\0\0331234567890-=\b\tqwertyuiop[]\n\0asdfghjkl;'\140\0\\zxcvbnm,./\0*\0 ";
	static const char shifted[] =
	    "\0\033!@#$%^&*()_+\b\tQWERTYUIOP{}\n\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 ";

	if(k==0xe0){extended=1;return;}
	if(extended){
		extended=0;
		if((k&127)==0x5b||(k&127)==0x5c){int bit=(k&127)==0x5b?1:2;if(k&128)super&=~bit;else super|=bit;return;}
		if((k&127)==0x1d){if(k&128)ctrl&=~2;else ctrl|=2;return;}
		if(k&128){extheld[k&127]=0;return;}
        if(extheld[k]&&!(super&&shift&&graphics&&(k==0x48||k==0x50||k==0x4b||k==0x4d)))return;
		int c=-1;
		switch(k){
		case 0x48:c=KEY_UP;break;case 0x50:c=KEY_DOWN;break;
		case 0x4b:c=KEY_LEFT;break;case 0x4d:c=KEY_RIGHT;break;
		case 0x47:c=KEY_HOME;break;case 0x4f:c=KEY_END;break;
		case 0x49:c=KEY_PGUP;break;case 0x51:c=KEY_PGDN;break;
		case 0x53:c=KEY_DEL;break;case 0x52:c=KEY_INS;break;
		case 0x1c:c='\n';break;
		}
        if(super&&graphics){
            int code=0;
            switch(c){case KEY_UP:code=KEY_WM_UP;break;case KEY_DOWN:code=KEY_WM_DOWN;break;
            case KEY_LEFT:code=KEY_WM_LEFT;break;case KEY_RIGHT:code=KEY_WM_RIGHT;break;
            case '\n':code=KEY_WM_NEW;break;}
            if(code){
                if(shift&&code>=KEY_WM_UP&&code<=KEY_WM_RIGHT)code=KEY_WM_RESIZE_UP+(code-KEY_WM_UP);
                extheld[k]=1;keypush(code);
            }return;
        }
		if(c>=0)keypush(c);
		return;
	}
	if(k==0x1d){ctrl|=1;return;}
	if(k==0x9d){ctrl&=~1;return;}
	if ((k & 127) == 42 || (k & 127) == 54) {
		int bit=(k&127)==42?1:2;
		if(k&128)shift&=~bit;else shift|=bit;
		return;
	}
	if(k&128){wmheld[k&127]=0;return;}
	if(k>=(int)sizeof(normal)||wmheld[k])return;
	if(super&&graphics){
		int code=wmkey(normal[k],shift!=0);
		if(code){wmheld[k]=1;keypush(code);return;}
		code=0;
		switch(normal[k]){
		case '\n':code=KEY_WM_NEW;break;case 'q':code=KEY_WM_CLOSE;break;
		case 'm':code=KEY_WM_MIN;break;case 'f':code=KEY_WM_MAX;break;
		case 'j':code=KEY_WM_NEXT;break;case 'k':code=KEY_WM_PREV;break;case 't':code=KEY_WM_FLOAT;break;
		}
		if(code&&!wmheld[k]){wmheld[k]=1;keypush(code);}
		return;
	}
	if(ctrl&&normal[k]>='a'&&normal[k]<='z'){keypush(normal[k]-'a'+1);return;}
	if (normal[k] && kw - kr < 128)
		keypush((shift ? shifted : normal)[k]);
}

/* Drain available bytes from both ports; each IRQ may cover multiple bytes.
 * Bound work so a broken controller cannot monopolize the kernel. */
void keyirq(void){
 if(!kbd_available)return;
 for(int i=0;i<32;i++){
  int status=in(0x64);if(!(status&1))break;
  int b=in(0x60);
  if(status&0xc0){if(status&32)packetcount=0;continue;}
  if(status&32)mousebyte(b);else keybyte(b);
 }
}

/* Buffered UART input lets Ctrl-C reach a running program without a read.
 * Never remove ordinary serial bytes just to inspect the interrupt key. */
static uchar serialq[512];
static uint sr,sw;
void serialpoll(void){
 if(!serial_available)return;
 for(int i=0;i<32&&sw-sr<sizeof(serialq)&&(in(0x3fd)&1);i++){
  int c=in(0x3f8);serialq[sw++%sizeof(serialq)]=c=='\r'?'\n':c;
 }
}
int takebreak(void){
 for(uint i=kr;i!=kw;i++)if(keys[i%128]==3){kr=i+1;return 1;}
 for(uint i=sr;i!=sw;i++)if(serialq[i%sizeof(serialq)]==3){sr=i+1;return 1;}
 return 0;
}
int input(int dev){
 if(dev!=4&&kr!=kw){if(keys[kr%128]==3&&consolejobactive())return -1;return keys[kr++%128];}
 if(dev!=3){serialpoll();if(sr!=sw){if(serialq[sr%sizeof(serialq)]==3&&consolejobactive())return -1;return serialq[sr++%sizeof(serialq)];}}
 return -1;
}
static int cmos(int r){out(0x70,r);return in(0x71);}
/* RTC samples must be valid in their reported encoding and stable across
 * the update-in-progress boundary. This system retains its 2000-2099 epoch. */
static int rtcdecode(const int raw[6], int mode, int a[6])
{
    static const uchar days[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    int pm = raw[3] & 128;
    for (int i = 0; i < 6; i++) {
        int v = raw[i];
        if (i == 3 && !(mode & 2))
            v &= 127;
        if (!(mode & 4)) {
            if ((v & 15) > 9 || (v >> 4) > 9)
                return -1;
            v = (v >> 4) * 10 + (v & 15);
        }
        a[i] = v;
    }
    if (!(mode & 2)) {
        if (a[3] < 1 || a[3] > 12)
            return -1;
        a[3] = a[3] % 12 + (pm ? 12 : 0);
    }
    if (a[0] < 0 || a[0] > 99 || a[1] < 1 || a[1] > 12 ||
        a[2] < 1 || a[3] < 0 || a[3] > 23 ||
        a[4] < 0 || a[4] > 59 || a[5] < 0 || a[5] > 59)
        return -1;
    int maxday = days[a[1] - 1] + (a[1] == 2 && a[0] % 4 == 0);
    return a[2] <= maxday ? 0 : -1;
}

static int rtcsample(int a[6])
{
    static const uchar regs[6] = {9,8,7,4,2,0};
    int timeout = 100000;
    while ((cmos(10) & 128) && --timeout)
        ;
    if (!timeout)
        return -1;
    int mode = cmos(11), raw[6];
    for (int i = 0; i < 6; i++)
        raw[i] = cmos(regs[i]);
    if ((cmos(10) & 128) || cmos(11) != mode)
        return -1;
    return rtcdecode(raw, mode, a);
}

int rtcepoch(uint *seconds)
{
    int a[6], prev[6], have=0;
    static const uchar mdays[]={31,28,31,30,31,30,31,31,30,31,30,31};
    for(int attempt=0;attempt<10;attempt++){
        if(rtcsample(a)<0){have=0;continue;}
        if(have&&!memcmp(a,prev,sizeof(a))){
            uint days=0;
            for(int y=1970;y<2000+a[0];y++)days+=365+(y%4==0&&(y%100!=0||y%400==0));
            for(int m=1;m<a[1];m++)days+=mdays[m-1]+(m==2&&a[0]%4==0);
            days+=a[2]-1;
            *seconds=days*86400u+a[3]*3600u+a[4]*60u+a[5];
            return 0;
        }
        memcpy(prev,a,sizeof(a));have=1;
    }
    return -1;
}

void rtcinfo(struct buf *b)
{
    int a[6], prev[6], have = 0;
    for (int attempt = 0; attempt < 10; attempt++) {
        if (rtcsample(a) < 0) {
            have = 0;
            continue;
        }
        if (have && !memcmp(a, prev, sizeof(a))) {
            word(b, "20");
            for (int i = 0; i < 6; i++) {
                if (i)
                    word(b, i <= 2 ? "-" : i == 3 ? " " : ":");
                if (a[i] < 10)
                    word(b, "0");
                num(b, a[i]);
            }
            word(b, "\n");
            return;
        }
        memcpy(prev, a, sizeof(a));
        have = 1;
    }
}

int inputready(int id){
 if(id==7)return mr!=mw;
 if(id==3)return kr!=kw;
 if(id!=4&&kr!=kw)return 1;
 if(!serial_available)return id==4;
 return sr!=sw||(in(0x3fd)&1);
}

/* Publish bytes only after every RDRAND sample succeeds. */
int hwentropy(uint addr,uint size)
{
    if(size>256)return -5;
    if(!valid(addr,size,1))return -14;
    if(!size)return 0;
    uint a,b,c,d,words[64];
    asm volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1));
    if(!(c&(1u<<30)))return -38;
    int result=0;
    for(uint i=0;i<(size+3)/4;i++){
        uchar ready;
        int left=10;
        do {asm volatile("rdrand %0; setc %1":"=r"(words[i]),"=qm"(ready)::"cc");}
        while(!ready && --left);
        if(!ready){result=-5;break;}
    }
    if(!result)memcpy((void*)addr,words,size);
    memset(words,0,sizeof(words));
    return result;
}
