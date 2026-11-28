#include "u.h"
char **env;
int sys(int n, uint a, uint b, uint c)
{
	asm volatile ("int $128":"+a" (n):"b"(a), "c"(b), "d"(c):"memory", "cc");
	return n;
}

void exit(int n)
{
	S(EXIT, n, 0, 0);
	for (;;);
}

void start(int ac, char **av, char **ev)
{
	env = ev;
	exit(main(ac, av));
}

int len(const char *s)
{
	int n = 0;
	while (s[n])
		n++;
	return n;
}

int cmp(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return (uchar)*a - (uchar)*b;
}

int eq(const char *a, const char *b)
{
	return !cmp(a, b);
}

int send(int f, const void *s, int n)
{
	while (n) {
		int m = write(f, s, n);
		if (m <= 0)
			return -1;
		s = (char *)s + m;
		n -= m;
	} return 0;
}

int put(int f, const char *s)
{
	return send(f, s, len(s));
}

void number(int f, uint v)
{
	char buf[16];
	int n = 16;
	do {
		buf[--n] = '0' + v % 10;
		v /= 10;
	} while (v);
	send(f, buf + n, 16 - n);
}

int integer(const char *s)
{
	int v = 0;
	if (!*s)
		return -1;
	while (*s) {
		int d = *s++ - '0';
		if (d < 0 || d > 9 || v > (2147483647 - d) / 10)
			return -1;
		v = v * 10 + d;
	}
	return v;
}

int stream(int in, int out)
{
	char b[512];
	int n;
	while ((n = read(in, b, sizeof(b))) > 0)
		if (send(out, b, n) < 0)
			return 1;
	return n < 0;
}

int show(const char *s)
{
	int f = open(s, RD);
	if (f < 0)
		return 1;
	int r = stream(f, 1);
	close(f);
	return r;
}

char *getenv(const char *n)
{
	for (char **p = env; *p; p++) {
		int i = 0;
		while (n[i] && n[i] == (*p)[i])
			i++;
		if (!n[i] && (*p)[i] == '=')
			return *p + i + 1;
	}
	return 0;
}

int join(char *d, int cap, const char *a, const char *b)
{
	int n = len(a), m = len(b);
	if (n + m + 2 > cap)
		return -1;
	while (*a)
		*d++ = *a++;
	if (n && d[-1] != '/')
		*d++ = '/';
	while ((*d++ = *b++));
	return 0;
}

int run(char **av, char **ev)
{
	for (char *s = av[0]; *s; s++)
		if (*s == '/')
			return exec(av[0], av, ev);
	char *path = getenv("PATH");
	if (!path)
		path = "/bin";
	while (1) {
		char dir[128], p[192];
		int n = 0;
		while (*path && *path != ':') {
			if (n == 127)
				return -1;
			dir[n++] = *path++;
		}
		dir[n] = 0;
		if (join(p, sizeof(p), dir, av[0]) == 0)
			exec(p, av, ev);
		if (!*path++)
			break;
	}
	return -1;
}
