#include "k.h"
void *memset(void *s, int c, uint n)
{
	uchar *p = s;
	while (n--)
		*p++ = c;
	return s;
}

void *memcpy(void *s, const void *v, uint n)
{
	uchar *p = s;
	const uchar *q = v;
	while (n--)
		*p++ = *q++;
	return s;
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
	while (n > 1 && *s)
		*d++ = *s++, n--;
	*d = 0;
}

static int pos;
static volatile ushort *screen = (void *)0xb8000;
void console(int c, int serialonly)
{
 if(c==12&&!serialonly){for(int i=0;i<2000;i++)screen[i]=0x720;pos=0;const char*s="\033[2J\033[H";while(*s)console(*s++,1);c='\r';}

	while (!(in(0x3fd) & 32));
	if (c == '\n') {
		out(0x3f8, '\r');
		while (!(in(0x3fd) & 32));
	}
	out(0x3f8, c);
	if (serialonly)
		return;
	if (c == '\n')
		pos += 80 - pos % 80;
	else if (c == '\r')
		pos -= pos % 80;
	else if (c == 8) {
		if (pos)
			pos--;
		screen[pos] = 0x720;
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

void panic(const char *s)
{
	asm volatile ("cli");
	while (*s)
		console(*s++, 0);
	console('\n', 0);
	for (;;)
		asm volatile ("hlt");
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
static void kbdwait(void)
{
	for (int i = 0; i < 100000; i++)
		if (!(in(0x64) & 2))
			return;
	panic("i8042 busy");
}

static int kbdbyte(void)
{
	for (int i = 0; i < 100000; i++)
		if (in(0x64) & 1)
			return in(0x60);
	return -1;
}

static void keyboard(void)
{
	kbdwait();
	out(0x64, 0xad);
	for (int i = 0; i < 32 && (in(0x64) & 1); i++)
		in(0x60);
	kbdwait();
	out(0x64, 0x20);
	int cfg = kbdbyte();
	if (cfg < 0)
		panic("i8042 configuration");
	kbdwait();
	out(0x64, 0x60);
	kbdwait();
	out(0x60, (cfg | 0x41) & ~0x10);
	kbdwait();
	out(0x64, 0xae);
	kbdwait();
	out(0x60, 0xf4);
	if (kbdbyte() != 0xfa)
		panic("keyboard enable");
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
	if (in(0x3ff) != 0x5a) {
		const char *msg = "COM1 unavailable";
		for (int j = 0; msg[j]; j++)
			screen[j] = 0x700 | msg[j];
		asm volatile ("cli");
		for (;;)
			asm volatile ("hlt");
	}
	keyboard();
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
	out(0x21, 0xfc);
	out(0xa1, 255);
	out(0x43, 0x36);
	out(0x40, 11932 & 255);
	out(0x40, 11932 >> 8);
	uint b, c, d;
	asm volatile ("cpuid":"=a" (a), "=b"(b), "=c"(c), "=d"(d):"a"(0));
	memcpy(cpu, &b, 4);
	memcpy(cpu + 4, &d, 4);
	memcpy(cpu + 8, &c, 4);
	asm volatile ("cpuid":"=a" (signature), "=b"(b), "=c"(c), "=d"(d):"a"(1));
}

static char keys[128];
static uint kr, kw;
static int shift;
void keyirq(void)
{
	static const char normal[] =
	    "\0\0331234567890-=\b\tqwertyuiop[]\n\0asdfghjkl;'\140\0\\zxcvbnm,./\0*\0 ";
	static const char shifted[] =
	    "\0\033!@#$%^&*()_+\b\tQWERTYUIOP{}\n\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 ";
	int k = in(0x60);
	if ((k & 127) == 42 || (k & 127) == 54) {
		shift = !(k & 128);
		return;
	}
	if (k < (int)sizeof(normal) && normal[k] && kw - kr < 128)
		keys[kw++ % 128] = (shift ? shifted : normal)[k];
}

int input(int dev)
{
	if (dev != 4 && kr != kw)
		return keys[kr++ % 128];
	if (dev != 3 && (in(0x3fd) & 1)) {
		int c = in(0x3f8);
		return c == '\r' ? '\n' : c;
	}
	return -1;
}
static int cmos(int r){out(0x70,r);return in(0x71);}
void rtcinfo(struct buf*b){
 int regs[]={9,8,7,4,2,0},a[6],prev[6]={-1};for(int attempt=0;attempt<10;attempt++){
 int timeout=100000;while((cmos(10)&128)&&--timeout);if(!timeout)return;int mode=cmos(11);
 for(int i=0;i<6;i++){int val=cmos(regs[i]),pm=i==3&&(val&128);if(i==3)val&=127;if(!(mode&4))val=(val>>4)*10+(val&15);if(i==3&&!(mode&2))val=val%12+(pm?12:0);a[i]=val;}
 if(!memcmp(a,prev,sizeof(a))){word(b,"20");for(int i=0;i<6;i++){if(i)word(b,i<=2?"-":i==3?" ":":");if(a[i]<10)word(b,"0");num(b,a[i]);}word(b,"\n");return;}memcpy(prev,a,sizeof(a));}
}
