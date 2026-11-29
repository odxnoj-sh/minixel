#include "k.h"
extern uchar _binary_build_consolefont_start[];
static void reg(ushort port, uchar i, uchar v)
{
	out(port, i);
	out(port + 1, v);
}

void fontload(void)
{
	reg(0x3c4, 0, 1);
	reg(0x3c4, 2, 4);
	reg(0x3c4, 4, 7);
	reg(0x3c4, 0, 3);
	reg(0x3ce, 4, 2);
	reg(0x3ce, 5, 0);
	reg(0x3ce, 6, 4);
	volatile uchar *v = (void *)0xa0000;
	for (int c = 32; c < 127; c++)
		for (int y = 0; y < 16; y++)
			v[32 * c + y] = _binary_build_consolefont_start[(c - 32) * 16 + y];
	reg(0x3c4, 0, 1);
	reg(0x3c4, 2, 3);
	reg(0x3c4, 4, 3);
	reg(0x3c4, 0, 3);
	reg(0x3ce, 4, 0);
	reg(0x3ce, 5, 16);
	reg(0x3ce, 6, 14);
}
