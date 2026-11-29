#include "k.h"
uint strlen(const char *s)
{
	return len(s);
}

int memcmp(const void *a, const void *b, uint n)
{
	const uchar *x = a, *y = b;
	while (n--) {
		if (*x != *y)
			return *x - *y;
		x++;
		y++;
	}
	return 0;
}

void *memmove(void *d, const void *s, uint n)
{
	if ((uint) d <= (uint) s)
		return memcpy(d, s, n);
	while (n) {
		--n;
		((char *) d)[n] = ((const char *) s)[n];
	} return d;
}

int strncmp(const char *a, const char *b, uint n)
{
	while (n--) {
		int c = (uchar) *a - (uchar) *b;
		if (c || !*a)
			return c;
		a++;
		b++;
	}
	return 0;
}

char *strncpy(char *d, const char *s, uint n)
{
	char *r = d;
	while (n--) {
		*d++ = *s;
		if (*s)
			s++;
	}
	return r;
}

int atoi(const char *s)
{
	int v = 0;
	while (*s >= '0' && *s <= '9') {
		if (v > (2147483647 - (*s - '0')) / 10)
			return -1;
		v = 10 * v + *s++ - '0';
	}
	return v;
}

uint sys_now(void)
{
	return ticks * 10;
}

uint netrand(void)
{
	static uint x;
	uint lo, hi;
	asm volatile ("rdtsc":"=a" (lo), "=d"(hi));
	x = (x ^ lo ^ hi) * 1664525 + 1013904223;
	return x;
}
