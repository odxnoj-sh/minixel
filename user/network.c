#include "u.h"
#include "netabi.h"
static int get(const char *p, char *s, int n)
{
	int f = open(p, RD);
	if (f < 0)
		return -1;
	int r = read(f, s, n - 1);
	close(f);
	if (r >= 0) {
		if (r && s[r - 1] == '\n')
			r--;
		s[r] = 0;
	}
	return r;
}

static int set(const char *p, const char *s)
{
	int f = open(p, WR);
	if (f < 0)
		return 1;
	int n = len(s), r = write(f, s, n);
	close(f);
	return r != n;
}

static int add(char *s, int n, const char *t)
{
	int a = len(s);
	if (len(t) >= n - a)
		return -1;
	while ((s[a++] = *t++));
	return 0;
}

struct chan {
	int clone, ctl, fd;
};
static void done(struct chan *c)
{
	if (c->fd >= 0)
		close(c->fd);
	if (c->ctl >= 0)
		close(c->ctl);
	if (c->clone >= 0)
		close(c->clone);
}

static int dial(struct chan *c, const char *proto, const char *ip, const char *port)
{
	*c = (struct chan) { -1, -1, -1 };
	char root[40], p[80], dir[60], id[4], cmd[80] = "connect ";
	if (join(root, 40, "/net", proto) || join(p, 80, root, "clone") || add(cmd, 80, ip)
	    || add(cmd, 80, "!") || add(cmd, 80, port))
		return -1;
	c->clone = open(p, RD);
	if (c->clone < 0)
		goto fail;
	int n = read(c->clone, id, 3);
	if (n < 2)
		goto fail;
	id[n - 1] = 0;
	join(dir, 60, root, id);
	join(p, 80, dir, "ctl");
	c->ctl = open(p, WR);
	if (c->ctl < 0 || put(c->ctl, cmd) < 0)
		goto fail;
	join(p, 80, dir, "data");
	c->fd = open(p, RW);
	if (c->fd >= 0)
		return 0;
      fail:done(c);
	return -1;
}

static int ipstr(const char *s)
{
	for (int k = 0; k < 4; k++) {
		int v = 0, n = 0;
		while (*s >= '0' && *s <= '9') {
			v = v * 10 + *s++ - '0';
			n++;
		}
		if (!n || n > 3 || v > 255 || (k < 3 ? *s++ != '.' : *s != 0))
			return 0;
	}
	return 1;
}

static void decimal(char *s, uint n)
{
	char v[12];
	int k = 0;
	do {
		v[k++] = '0' + n % 10;
		n /= 10;
	} while (n);
	while (k)
		*s++ = v[--k];
	*s = 0;
}

static int u16(const uchar *p)
{
	return p[0] * 256 + p[1];
}

static int dname(const uchar *b, int size, int *off, char *out)
{
	int p = *off, used = 0, jump = 0;
	for (int k = 0; k < 128; k++) {
		if (p >= size)
			return -1;
		uint l = b[p++];
		if ((l & 192) == 192) {
			if (p >= size)
				return -1;
			if (!jump)
				*off = p + 1;
			jump = 1;
			p = ((l & 63) << 8) + b[p];
			continue;
		}
		if (l > 63 || p + (int) l > size || used + (int) l + 1 >= 255)
			return -1;
		if (!l) {
			if (!jump)
				*off = p;
			out[used] = 0;
			return 0;
		}
		if (used)
			out[used++] = '.';
		while (l--) {
			int c = b[p++];
			if (c < 33 || c > 126 || c == '.')
				return -1;
			out[used++] = (c >= 'A' && c <= 'Z') ? c + 32 : c;
		}
	}
	return -1;
}

static int resolve(const char *name, const char *server, char *result)
{
	if (ipstr(name)) {
		result[0] = 0;
		return add(result, 16, name);
	}
	char ip[32];
	const char *port = "53";
	if (server) {
		ip[0] = 0;
		if (add(ip, 32, server))
			return -1;
		for (char *s = ip; *s; s++)
			if (*s == '!') {
				*s = 0;
				port = s + 1;
				break;
			}
	} else if (get("/net/dns", ip, 32) < 0)
		return -1;
	if (!ipstr(ip) || eq(ip, "0.0.0.0"))
		return -1;
	uchar q[512] = { 0 };
	uint lo, hi;
	asm volatile ("rdtsc":"=a" (lo), "=d"(hi));
	uint xid = (lo ^ hi ^ (uint) S(GETPID, 0, 0, 0) * 4177) & 65535;
	q[0] = xid >> 8;
	q[1] = xid;
	q[2] = 1;
	q[5] = 1;
	int p = 12;
	const char *s = name;
	if (!*s || len(s) > 253)
		return -1;
	while (*s) {
		int start = p++;
		while (*s && *s != '.') {
			if (p - start > 63)
				return -1;
			q[p++] = *s++;
		}
		if (p == start + 1)
			return -1;
		q[start] = p - start - 1;
		if (*s)
			s++;
	}
	q[p++] = 0;
	q[p++] = 0;
	q[p++] = 1;
	q[p++] = 0;
	q[p++] = 1;
	char expected[256], answer[256];
	int off = 12;
	if (dname(q, p, &off, expected) < 0)
		return -1;
	struct chan c;
	if (dial(&c, "udp", ip, port) < 0)
		return -1;
	int n = write(c.fd, q, p) == p ? read(c.fd, q, sizeof(q)) : -1;
	done(&c);
	if (n < 12 || u16(q) != (int) xid || (q[2] & 0xfa) != 0x80 || (q[3] & 15)
	    || u16(q + 4) != 1)
		return -1;
	int records = u16(q + 6);
	off = 12;
	if (dname(q, n, &off, answer) || !eq(answer, expected) || off + 4 > n || u16(q + off) != 1
	    || u16(q + off + 2) != 1)
		return -1;
	off += 4;
	for (int i = 0; i < records; i++) {
		if (dname(q, n, &off, answer) || off + 10 > n)
			return -1;
		int type = u16(q + off), cl = u16(q + off + 2), bytes = u16(q + off + 8);
		off += 10;
		if (off + bytes > n)
			return -1;
		if (cl == 1 && eq(answer, expected)) {
			if (type == 1 && bytes == 4) {
				result[0] = 0;
				for (int j = 0; j < 4; j++) {
					char val[4];
					decimal(val, q[off + j]);
					if (j)
						add(result, 16, ".");
					add(result, 16, val);
				}
				return 0;
			}
			if (type == 5) {
				int v = off;
				if (dname(q, n, &v, expected) || v != off + bytes)
					return -1;
			}
		}
		off += bytes;
	}
	return -1;
}

#define CMD(x) static int __attribute__((unused)) u_##x(int ac,char**av)
CMD(ifconfig)
{
	if (ac == 1)
		return show("/net/ether0/addr") || show("/net/ip");
	if (ac != 3)
		return 2;
	char s[64] = "";
	return add(s, 64, av[1]) || add(s, 64, " ") || add(s, 64, av[2]) || set("/net/ip", s);
}

CMD(route)
{
	return ac == 1 ? show("/net/route") : ac == 2 ? set("/net/route", av[1]) : 2;
}

CMD(netstat)
{
	(void) ac;
	(void) av;
	return show("/kern/network");
}

CMD(dhclient)
{
	(void) av;
	if (ac != 1 || set("/net/ip", "dhcp"))
		return 1;
	char ip[64];
	for (int i = 0; i < 120; i++) {
		char status[64];
		if (get("/net/ether0/status", status, 64) > 0 && eq(status, "link up\nlease bound")
		    && get("/net/ip", ip, 64) > 0) {
			put(1, ip);
			put(1, "\n");
			return 0;
		}
		S(SLEEP, 10, 0, 0);
	}
	return 1;
}

CMD(host)
{
	char ip[16];
	if (ac < 2 || ac > 3 || resolve(av[1], ac == 3 ? av[2] : 0, ip) < 0)
		return 1;
	put(1, ip);
	put(1, "\n");
	return 0;
}

CMD(ping)
{
	char ip[16], reply[32];
	if (ac != 2 || resolve(av[1], 0, ip))
		return 1;
	struct chan c;
	if (dial(&c, "icmp", ip, "1"))
		return 1;
	int ok = write(c.fd, "minixel", 7) == 7 && read(c.fd, reply, sizeof(reply)) == 15;
	if (ok) {
		put(1, "reply from ");
		put(1, ip);
		put(1, "\n");
	}
	done(&c);
	return !ok;
}

CMD(nc)
{
	char ip[16];
	if (ac != 3 || resolve(av[1], 0, ip))
		return 2;
	struct chan c;
	if (dial(&c, "tcp", ip, av[2]))
		return 1;
	int r = stream(0, c.fd) || put(c.ctl, "shutdown") < 0 || stream(c.fd, 1);
	done(&c);
	return r;
}

CMD(httpget)
{
	if (ac != 2)
		return 2;
	const char *scheme = "http://";
	char *s = av[1];
	while (*scheme)
		if (*scheme++ != *s++)
			return 2;
	char host[128], port[8] = "80", ip[16];
	int n = 0;
	while (*s && *s != '/' && *s != ':') {
		if (n == 127 || *s < 33)
			return 2;
		host[n++] = *s++;
	}
	host[n] = 0;
	if (*s == ':') {
		s++;
		n = 0;
		while (*s >= '0' && *s <= '9') {
			if (n == 5)
				return 2;
			port[n++] = *s++;
		}
		port[n] = 0;
		if (!n)
			return 2;
	}
	if (*s && *s != '/')
		return 2;
	for (char *p = s; *p; p++)
		if (*p < 33)
			return 2;
	if (resolve(host, 0, ip))
		return 1;
	struct chan c;
	if (dial(&c, "tcp", ip, port))
		return 1;
	int r = put(c.fd, "GET ") || put(c.fd, *s ? s : "/") || put(c.fd, " HTTP/1.0\r\nHost: ")
	    || put(c.fd, host) || put(c.fd, "\r\nConnection: close\r\n\r\n") || stream(c.fd, 1);
	done(&c);
	return !!r;
}

CMD(telnet)
{
	char ip[16];
	if (ac < 2 || ac > 3 || resolve(av[1], 0, ip))
		return 2;
	struct chan c;
	if (dial(&c, "tcp", ip, ac == 3 ? av[2] : "23"))
		return 1;
	int sender = fork();
	if (sender < 0) {
		done(&c);
		return 1;
	}
	if (!sender) {
		uchar ch;
		while (read(0, &ch, 1) == 1) {
			if (ch == 255 && send(c.fd, &ch, 1) < 0)
				break;
			if (ch == '\n' && put(c.fd, "\r") < 0)
				break;
			if (send(c.fd, &ch, 1) < 0)
				break;
		}
		put(c.ctl, "shutdown");
		exit(0);
	}
	uchar ch, state = 0, cmd = 0;
	int n;
	while ((n = read(c.fd, &ch, 1)) == 1) {
		if (!state) {
			if (ch == 255)
				state = 1;
			else
				send(1, &ch, 1);
		} else if (state == 1) {
			if (ch == 255) {
				send(1, &ch, 1);
				state = 0;
			} else if (ch == 250)
				state = 3;
			else if (ch >= 251 && ch <= 254) {
				cmd = ch;
				state = 2;
			} else
				state = 0;
		} else if (state == 2) {
			if (cmd == 251 || cmd == 253) {
				uchar response[] = { 255, cmd == 251 ? 254 : 252, ch };
				send(c.fd, response, 3);
			}
			state = 0;
		} else if (state == 3) {
			if (ch == 255)
				state = 4;
		} else
			state = ch == 240 ? 0 : 3;
	}
	S(KILL, sender, 0, 0);
	wait(sender, 0);
	done(&c);
	return n < 0;
}

int main(int ac, char **av)
{
	return PROGRAM(ac, av);
}
