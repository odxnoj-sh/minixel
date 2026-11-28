#include "k.h"
#define FRAMES 16384
static uchar avail[FRAMES / 8], busy[FRAMES / 8];
static uint pd[1024] __attribute__((aligned(4096))), pt[16][1024] __attribute__((aligned(4096)));
uint memtotal, usable, used, limit;
extern char bend[], readonly_end[];
static int bit(uchar *b, uint i)
{
	return b[i / 8] & (1 << (i % 8));
}

static void set(uchar *b, uint i, int v)
{
	if (v)
		b[i / 8] |= 1 << (i % 8);
	else
		b[i / 8] &= ~(1 << (i % 8));
}

struct region {
	unsigned long long base, size;
	uint type;
} __attribute__((packed));
void memory(void)
{
	struct region *r = (void *)0x5000;
	int n = *(volatile ushort *)0x4ffc;
	for (int pass = 0; pass < 2; pass++)
		for (int i = 0; i < n; i++) {
			if ((r[i].type != 1) != pass || r[i].base >= FRAMES * PAGE)
				continue;
			unsigned long long end = r[i].base + r[i].size;
			if (end < r[i].base)
				panic("bad E820 range");
			uint hi = end > FRAMES * PAGE ? FRAMES * PAGE : (uint)end, lo = r[i].base;
			if (!pass && hi > limit)
				limit = hi;
			uint first = pass ? lo / PAGE : (lo + 4095) / PAGE, last =
			    pass ? (hi + 4095) / PAGE : hi / PAGE;
			for (uint j = first; j < last; j++)
				set(avail, j, !pass);
		}
	limit /= PAGE;
	memtotal = limit * PAGE;
	for (uint i = 0; i < limit; i++) {
		if (i * PAGE < (uint)bend)
			set(avail, i, 0);
		if (bit(avail, i))
			usable++;
		if (i)
			pt[i / 1024][i % 1024] =
			    i *
			    PAGE | ((i * PAGE >= 0x100000 && i * PAGE < (uint)readonly_end) ? 1 :
				    3);
		pd[i / 1024] = (uint)pt[i / 1024] | 3;
	}
	if (!usable)
		panic("no usable frames");
	asm volatile ("mov %0,%%cr3"::"r" (pd):"memory");
	uint cr;
	asm volatile ("mov %%cr0,%0":"=r" (cr));
	cr |= 0x80010000;
	asm volatile ("mov %0,%%cr0"::"r" (cr):"memory");
}

uint *page(void)
{
	for (uint i = 0; i < limit; i++)
		if (bit(avail, i) && !bit(busy, i)) {
			set(busy, i, 1);
			used++;
			return memset((void *)(i * PAGE), 0, PAGE);
		}
	return 0;
}

void release(void *p)
{
	uint i = (uint)p / PAGE;
	if (((uint)p & (PAGE-1)) || i >= limit || !bit(avail,i) || !bit(busy, i))
		panic("bad frame release");
	set(busy, i, 0);
	used--;
}

void activate(struct proc *p)
{
	asm volatile ("mov %0,%%cr3"::"r" (p ? p->pd : pd):"memory");
}

int space(struct proc *p)
{
	p->pd = page();
	if (!p->pd)
		return -1;
	p->pt = page();
	if (!p->pt) {
		release(p->pd);
		p->pd = 0;
		return -1;
	}
	memcpy(p->pd, pd, PAGE);
	p->pd[BASE >> 22] = (uint)p->pt | 7;
	return 0;
}

void drop(struct proc *p)
{
	if (!p->pd)
		return;
	for (int i = 0; i < 1024; i++)
		if (p->pt[i])
			release((void *)(p->pt[i] & ~4095u));
	release(p->pt);
	release(p->pd);
	p->pt = p->pd = 0;
}

int map(struct proc *p, uint addr, int wr)
{
	uint i = (addr - BASE) >> 12;
	if (i >= 1024 || p->pt[i])
		return -1;
	uint *v = page();
	if (!v)
		return -1;
	p->pt[i] = (uint)v | 5 | (wr ? 2 : 0);
	return 0;
}

int valid(uint a, uint n, int wr)
{
	if (!n)
		return 1;
	if (a < BASE || a >= TOP || n > TOP - a)
		return 0;
	for (uint i = (a - BASE) >> 12; i <= ((a + n - 1 - BASE) >> 12); i++) {
		uint v = cur->pt[i];
		if (!(v & 1) || (wr && !(v & 2)))
			return 0;
	}
	return 1;
}

int ustr(uint a, char *d, int cap)
{
	for (int i = 0; i < cap; i++) {
		if (!valid(a + i, 1, 0))
			return -1;
		d[i] = *(char *)(a + i);
		if (!d[i])
			return 0;
	}
	return -1;
}
int grow(int delta){
 uint old=cur->brkend,top=TOP-17*PAGE;
 if(delta<0?0u-(uint)delta>old-cur->brkbase:(uint)delta>top-old)return -1;
 uint end=old+delta,lo=(old+4095)&~4095u,hi=(end+4095)&~4095u;
 uint va=lo;for(;va<hi;va+=PAGE)if(map(cur,va,1)<0)break;
 int failed=va<hi;if(failed){hi=lo;lo=va;}
 for(va=hi;va<lo;va+=PAGE){uint*pte=&cur->pt[(va-BASE)/PAGE];uint v=*pte;*pte=0;asm volatile("invlpg (%0)"::"r"(va):"memory");release((void*)(v&~4095u));}
 if(failed)return -1;cur->brkend=end;return old;
}
