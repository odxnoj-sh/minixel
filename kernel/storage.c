#include "k.h"
#define MAX_BANK 65537u
static uint banksectors=2049u;
#define BANK banksectors
#define SECTORS (1u+2u*BANK)
#define CAPACITY ((BANK-1)*512)
struct header {
	uint magic, gen, bytes, hash, check;
};
static union {
	uint w[128];
	uchar b[512];
} sector;
static int active = -1, writing, failed;
static uint length, offset, hash, base, generation, capacity;
static const char *state = "absent";
int mounted;
static uint checksum(uint h, const uchar *b, uint n)
{
	while (n--)
		h = (h ^ *b++) * 16777619;
	return h;
}

static void delay(void)
{
	for (int i = 0; i < 4; i++)
		in(0x3f6);
}

static int ready(int data)
{
	delay();
	for (int i = 0; i < 200000; i++) {
		uint s = in(0x1f7);
		if (s == 0xff || !s)
			return -1;
		if (s & 128)
			continue;
		if (s & 33)
			return -1;
		if (!data || (s & 8))
			return 0;
	}
	return -1;
}

static void words(void *mem, int wr)
{
	ushort *p = mem;
	for (int i = 0; i < 256; i++)
		if (wr)
			asm volatile ("outw %0,%1"::"a" (p[i]), "d"((ushort)0x1f0));
	else
	asm volatile ("inw %1,%0":"=a" (p[i]):"d"((ushort)0x1f0));
}

static int block(uint lba, int wr)
{
	if (lba >= SECTORS || lba >= capacity)
		return -1;
	out(0x1f6, 0xe0 | ((lba>>24)&15));
	delay();
	out(0x1f2, 1);
	out(0x1f3, lba);
	out(0x1f4, lba >> 8);
	out(0x1f5, lba >> 16);
	out(0x1f7, wr ? 0x30 : 0x20);
	if (ready(1) < 0)
		return -1;
	words(sector.b, wr);
	return ready(0);
}

static int flush(void)
{
	out(0x1f7, 0xe7);
	return ready(0);
}

static void begin(int w, int bank, uint bytes)
{
	writing = w;
	base = 2 + bank * BANK;
	offset = 0;
	length = bytes;
	hash = 2166136261u;
	failed = 0;
}

int storageio(void *mem, uint n)
{
	if (failed || offset > length || n > length - offset)
		return -1;
	uchar *p = mem;
	while (n) {
		uint k = offset % 512, m = 512 - k;
		if (m > n)
			m = n;
		if (!k && !writing && block(base + offset / 512, 0) < 0) {
			failed = 1;
			return -1;
		}
		if (writing)
			memcpy(sector.b + k, p, m);
		else
			memcpy(p, sector.b + k, m);
		hash = checksum(hash, p, m);
		offset += m;
		p += m;
		n -= m;
		if (writing && offset % 512 == 0 && block(base + offset / 512 - 1, 1) < 0) {
			failed = 1;
			return -1;
		}
	}
	return 0;
}

static int inspect(int bank, struct header *h)
{
	uint lba = 1 + bank * BANK;
	if (block(lba, 0) < 0)
		return -1;
	int blank = 1;
	for (int i = 0; i < 128; i++)
		if (sector.w[i])
			blank = 0;
	if (blank)
		return 0;
	memcpy(h, sector.b, sizeof(*h));
	if (h->magic != 0x3142584d || !h->gen || h->bytes > CAPACITY
	    || h->check != checksum(2166136261u, sector.b, 16))
		return -1;
	begin(0, bank, h->bytes);
	uchar buf[128];
	while (offset < length) {
		uint n = length - offset;
		if (n > sizeof(buf))
			n = sizeof(buf);
		if (storageio(buf, n) < 0)
			return -1;
	}
	return hash == h->hash ? 1 : -1;
}

int storageinit(void)
{
	out(0x3f6, 2);
	out(0x1f6, 0xa0);
	delay();
	out(0x1f2, 0);
	out(0x1f3, 0);
	out(0x1f4, 0);
	out(0x1f5, 0);
	out(0x1f7, 0xec);
	if (ready(1) < 0)
		return 0;
	words(sector.b, 0);
	capacity = sector.w[30];
	state = "unrecognized";
	if (capacity < 4099u || capacity > 1u+2u*MAX_BANK || block(0, 0) < 0)
		return 0;
	const char ident[] = "MINIXEL HOME SNAPSHOT 1";
	for (uint i = 0; i < sizeof(ident); i++)
		if (sector.b[i] != ident[i])
			return 0;
	uint bank=sector.w[9];
	if (bank<2049u||bank>MAX_BANK||sector.w[8]!=1u+2u*bank||capacity!=sector.w[8])
		return 0;
	banksectors=bank;
	struct header h[2] = { { 0 } };
	int valid[2];
	for (int i = 0; i < 2; i++)
		valid[i] = inspect(i, h + i);
	int first = valid[1] == 1 && (valid[0] != 1 || h[1].gen > h[0].gen);
	for (int j = 0; j < 2; j++) {
		int i = first ^ j;
		if (valid[i] != 1)
			continue;
		begin(0, i, h[i].bytes);
		if (snapshot(0) == 0 && offset == length) {
			active = i;
			generation = h[i].gen;
			state = "ready";
			return mounted = 1;
		}
	}
	if (!valid[0] && !valid[1]) {
		state = "ready";
		return mounted = 1;
	}
	state = "invalid";
	return 0;
}

int commit(void)
{
	if (!mounted || generation == 0xffffffff)
		return -1;
	int bank = active == 0 ? 1 : 0;
	begin(1, bank, CAPACITY);
	if (snapshot(1) < 0)
		return -1;
	if (offset % 512) {
		memset(sector.b + offset % 512, 0, 512 - offset % 512);
		if (block(base + offset / 512, 1) < 0)
			return -1;
	}
	if (flush() < 0)
		return -1;
	struct header h = { 0x3142584d, generation + 1, offset, hash, 0 };
	h.check = checksum(2166136261u, (uchar *)&h, 16);
	memset(sector.b, 0, 512);
	memcpy(sector.b, &h, sizeof(h));
	if (block(base - 1, 1) < 0 || flush() < 0) {
		mounted = 0;
		state = "commit-error";
		return -1;
	}
	active = bank;
	generation = h.gen;
	return 0;
}

void storageinfo(struct buf *b)
{
	word(b, "state ");
	word(b, state);
	word(b, "\n");
	if (mounted) {
		word(b, "subtree /home\n");
		field(b, "generation", generation);
		field(b, "capacity_bytes", CAPACITY);
	}
}

int storagefinished(void)
{
	return !failed && offset == length;
}
