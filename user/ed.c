#include "u.h"
#define LINES 128
#define WIDTH 256
static char lines[LINES][WIDTH], file[128];
static int count, current, dirty;
static int getline(int f, char *s)
{
	int n = 0, m;
	char c;
	while ((m = read(f, &c, 1)) == 1) {
		if (n == WIDTH - 1)
			return -1;
		s[n++] = c;
		if (c == '\n')
			break;
	}
	s[n] = 0;
	return m < 0 ? -1 : n;
}

static void copyline(char *d, const char *s)
{
	while ((*d++ = *s++));
}

static int insert(int at, const char *s)
{
	if (count >= LINES || at < 0 || at > count || len(s) >= WIDTH)
		return -1;
	for (int i = count; i > at; i--)
		copyline(lines[i], lines[i - 1]);
	copyline(lines[at], s);
	count++;
	current = at + 1;
	return 0;
}

static int address(char **s)
{
	char *p = *s;
	if (*p == '.') {
		(*s)++;
		return current;
	}
	if (*p == '$') {
		(*s)++;
		return count;
	}
	if (*p < '0' || *p > '9')
		return -1;
	int n = 0;
	while (*p >= '0' && *p <= '9') {
		if (n > LINES)
			return -2;
		n = n * 10 + *p++ - '0';
	}
	*s = p;
	return n;
}

static int command(char *line)
{
	char *p = line;
	int first = address(&p), last = first;
	if (*p == ',') {
		p++;
		last = address(&p);
		if (first == -1)
			first = 1;
		if (last == -1)
			last = count;
	}
	char c = *p++;
	if (c == 'q' || c == 'Q')
		return c == 'q' && dirty ? -1 : 1;
	if (c == 'w') {
		while (*p == ' ')
			p++;
		char *name = *p ? p : file;
		if (!*name || len(name) >= 128)
			return -1;
		int f = open(name, WR | CREATE | TRUNC);
		if (f < 0)
			return -1;
		int bytes = 0;
		for (int i = 0; i < count; i++) {
			if (put(f, lines[i]) < 0) {
				close(f);
				return -1;
			}
			bytes += len(lines[i]);
		}
		close(f);
		copyline(file, name);
		dirty = 0;
		number(1, bytes);
		put(1, "\n");
		return 0;
	}
	if (c == '=') {
		number(1, last == -1 ? count : last);
		put(1, "\n");
		return 0;
	}
	if (first == -1)
		first = last = current;
	if (first < 0 || last < first || last > count)
		return -1;
	if (c == 'a' || c == 'i') {
		int at = c == 'i' && first ? first - 1 : last;
		char s[WIDTH];
		int n;
		while ((n = getline(0, s)) > 0 && !eq(s, ".\n")) {
			if (insert(at++, s) < 0)
				return -1;
			dirty = 1;
		}
		return n < 0 ? -1 : 0;
	}
	if (!first)
		return -1;
	if (c == 'p') {
		for (int i = first - 1; i < last; i++)
			put(1, lines[i]);
		current = last;
		return 0;
	}
	if (c == 'd') {
		int num = last - first + 1;
		for (int i = first - 1; i < count - num; i++)
			copyline(lines[i], lines[i + num]);
		count -= num;
		current = first <= count ? first : count;
		dirty = 1;
		return 0;
	}
	return -1;
}

int main(int ac, char **av)
{
	if (ac > 2)
		return 2;
	if (ac == 2) {
		if (len(av[1]) >= 128)
			return 2;
		copyline(file, av[1]);
		int f = open(file, RD);
		if (f >= 0) {
			char s[WIDTH];
			int n;
			while ((n = getline(f, s)) > 0)
				if (insert(count, s) < 0)
					return 1;
			close(f);
			if (n < 0)
				return 1;
		}
	}
	char cmd[WIDTH];
	int n;
	while ((n = getline(0, cmd)) > 0) {
		if (cmd[n - 1] == '\n')
			cmd[--n] = 0;
		int r = command(cmd);
		if (r > 0)
			return 0;
		if (r < 0)
			put(2, "?\n");
	}
	return n < 0 || dirty;
}
