#include "k.h"
#define NN 512
#define ND 600
#define PAGES 32
struct inode {
	int type, mode, links, refs, aux, pid, size;
	const uchar *rom;
	uint romsize;
	uchar *pages[PAGES];
};
struct dent {
	int ino, dir;
	char name[32];
};
struct file {
	int refs, node, flags, pos, size, slot;
	char *snap;
};
static struct inode nodes[NN];
static struct dent names[ND];
static struct file files[NOPEN];
static int procroot, cons;
const char *knames[] =
    { "version", "arch", "hostname", "boot", "cpu", "uptime", "memory", "frames", "scheduler",
"interrupts", "syscalls", "devices", "files", "trace", "tracectl", "storage", "limits", "network", "identity", "tracesummary","rtc","power","heap",0 };
const char *pnames[] = { "status", "stat", "maps", "fd", "cmdline", 0 };

static int entry(int dir, const char *s)
{
	for (int i = 0; i < ND; i++)
		if (names[i].ino && names[i].dir == dir && eq(names[i].name, s))
			return i;
	return -1;
}

static int parent(int dir)
{
	if (dir == 1)
		return 1;
	for (int i = 0; i < ND; i++)
		if (names[i].ino == dir)
			return names[i].dir;
	return nodes[dir].pid ? procroot : 0;
}

static int attach(int dir, int node, const char *s)
{
	if (dir < 1 || dir >= NN || nodes[dir].type != DIR || node < 1 || node >= NN ||
	    !*s || eq(s, ".") || eq(s, "..") || len(s) >= 32 || entry(dir, s) >= 0)
		return -1;
	for (int i = 0; i < ND; i++)
		if (!names[i].ino) {
			names[i].ino = node;
			names[i].dir = dir;
			copy(names[i].name, s, 32);
			nodes[node].links++;
			return node;
		}
	return -1;
}

static int create(int dir, const char *s, int typ, int mode, int aux, int pid)
{
	for (int i = 2; i < NN; i++)
		if (!nodes[i].type) {
			if (attach(dir, i, s) < 0)
				return -1;
			nodes[i].type = typ;
			nodes[i].mode = mode;
			nodes[i].aux = aux;
			nodes[i].pid = pid;
			return i;
		}
	return -1;
}

static void clear(int i)
{
	struct inode *n = nodes + i;
	for (int j = 0; j < PAGES; j++)
		if (n->pages[j]) {
			release(n->pages[j]);
			n->pages[j] = 0;
		}
	n->rom = 0;
	n->romsize = 0;
	n->size = 0;
}

static void collect(int i)
{
	if (!nodes[i].refs && !nodes[i].links) {
		clear(i);
		memset(nodes + i, 0, sizeof(nodes[i]));
	}
}

static void detach(int e)
{
	int i = names[e].ino;
	names[e].ino = 0;
	nodes[i].links--;
	collect(i);
}

static int walk(const char *s, int wantparent, char *last)
{
	if (!*s)
		return -1;
	int dir = *s == '/' ? 1 : cur ? cur->cwd : 0;
	while (*s) {
		while (*s == '/')
			s++;
		if (!*s)
			break;
		char part[32];
		int n = 0;
		while (*s && *s != '/') {
			if (n == 31)
				return -1;
			part[n++] = *s++;
		}
		part[n] = 0;
		if (dir < 1 || dir >= NN || nodes[dir].type != DIR || !(nodes[dir].mode & 0100))
			return -1;
		if (wantparent && !*s) {
			if (eq(part, ".") || eq(part, ".."))
				return -1;
			copy(last, part, 32);
			return dir;
		}
		if (eq(part, "."))
			continue;
		if (eq(part, "..")) {
			dir = parent(dir);
			if (!dir)
				return -1;
			continue;
		}
		if(dir==procroot&&cur&&eq(part,"self")){struct buf b={part,0,31};num(&b,cur->pid);part[b.n]=0;}
		int e = entry(dir, part);
		if (e < 0)
			return -1;
		dir = names[e].ino;
		if (*s && nodes[dir].type != DIR)
			return -1;
	}
	return wantparent ? -1 : dir;
}

int lookup(const char *s)
{
	return walk(s, 0, 0);
}

static int add(const char *s, int t, int m, int aux)
{
	char last[32];
	int d = walk(s, 1, last);
	return d < 1 ? -1 : create(d, last, t, m, aux, 0);
}

extern uchar _binary_build_root_start[], _binary_build_root_end[];
void fsinit(void)
{
	nodes[1] = (struct inode) {.type = DIR,.mode = 0755,.links = 1 };
	const char *dirs[] =
	    { "/bin", "/dev", "/etc", "/home", "/kern", "/proc", "/tmp", "/usr", "/usr/share",
   "/usr/share/misc", "/usr/share/man", 0 };
	for (int i = 0; dirs[i]; i++)
		if (add(dirs[i], DIR, 0755, 0) < 0)
			panic("root directory");
	int dev = lookup("/dev"), kern = lookup("/kern");
	procroot = lookup("/proc");
	const char *ds[] = { "cons", "null", "zero", "kbd", "serial", "vga" };
	for (int i = 0; i < 6; i++) {
		int id = create(dev, ds[i], DEV, i == 3 ? 0400 : i == 5 ? 0200 : 0600, i == 5 ? 8 : i, 0);
		if (id < 0)
			panic("root device creation");
		if (!i)
			cons = id;
	}
	if (hasfb && create(dev,"fb",DEV,0200,6,0) < 0)
		panic("framebuffer device creation");
	if (hasmouse && create(dev,"mouse",DEV,0400,7,0) < 0)
		panic("mouse device creation");
	for (int i = 0; knames[i]; i++)
		if (create(kern, knames[i], INFO, (i == 14 || i==21) ? 0600 : 0400, i, 0) < 0)
			panic("kernel information file creation");
	nodes[dev].mode = nodes[kern].mode = nodes[procroot].mode = 0555;
	uchar *p = _binary_build_root_start, *end = _binary_build_root_end;
	while (p < end) {
		uint n;
		if (end - p < 68)
			panic("root header");
		memcpy(&n, p, 4);
		if (n > (uint)(end - p - 68) || p[67] || n > PAGES * PAGE)
			panic("root extent");
		int id = add((char *)p + 4, REG, p[5] == 'b' ? 0555 : 0444, 0);
		if (id < 0)
			panic("root path");
		nodes[id].rom = p + 68;
		nodes[id].romsize = n;
		nodes[id].size = n;
		p += 68 + n;
	}
}

int contents(int i, uint off, void *d, uint n)
{
	if (i < 1 || i >= NN || nodes[i].type != REG)
		return -1;
	struct inode *f = nodes + i;
	if (off >= (uint)f->size)
		return 0;
	if (n > (uint)f->size - off)
		n = f->size - off;
	uint total = n;
	while (n) {
		uint j = off / PAGE, k = off % PAGE, m = PAGE - k;
		if (m > n)
			m = n;
		if (f->pages[j])
			memcpy(d, f->pages[j] + k, m);
		else {
			uint r = f->rom && off < f->romsize ? f->romsize - off : 0;
			if (r > m)
				r = m;
			if (r)
				memcpy(d, f->rom + off, r);
			memset((char *)d + r, 0, m - r);
		}
		d = (char *)d + m;
		off += m;
		n -= m;
	} return total;
}

int executable(int i)
{
	return i > 0 && i < NN && nodes[i].type == REG && (nodes[i].mode & 0100);
}

static int fdslot(int first)
{
	for (int i = first; i < NF; i++)
		if (cur->fd[i] < 0)
			return i;
	return -1;
}

static int opened(int node, int flags)
{
	int fd = fdslot(0);
	if (fd < 0)
		return -1;
	for (int i = 0; i < NOPEN; i++)
		if (!files[i].refs) {
			struct file *f = &files[i];
			*f = (struct file) {.refs = 1,.node = node,.flags = flags };
			struct inode *n = nodes + node;
			if(n->type==DEV&&n->aux==6&&displayopen()<0){f->refs=0;return -1;}
			if(n->type==NET){f->slot=netopen(n->aux);if(f->slot==-1){f->refs=0;return -1;}}
			if (n->type == INFO && (flags & 3) != WR) {
				f->snap = (void *)page();
				if (!f->snap) {
					f->refs = 0;
					return -1;
				}
				f->size = info(n->aux, n->pid, f->snap, PAGE);
			}
			n->refs++;
			cur->fd[fd] = i;
			return fd;
		}
	return -1;
}

static void shut(struct proc *p, int fd)
{
	int k = p->fd[fd];
	if (k < 0)
		return;
	p->fd[fd] = -1;
	struct file *f = files + k;
	if (!--f->refs) {
		if (f->snap)
			release(f->snap);
		if(nodes[f->node].type==DEV&&nodes[f->node].aux==6)displayclose();
		if(nodes[f->node].type==NET)netclose(f->slot);
		nodes[f->node].refs--;
		collect(f->node);
	}
	wakeio();
}

void rootfds(struct proc *p)
{
	p->cwd = 1;
	nodes[1].refs++;
	for (int i = 0; i < NF; i++)
		p->fd[i] = -1;
	if (opened(cons, RD) != 0 || opened(cons, WR) != 1 || opened(cons, WR) != 2)
		panic("init descriptors");
}

void inherit(struct proc *p, struct proc *q)
{
	p->cwd = q->cwd;
	nodes[p->cwd].refs++;
	for (int i = 0; i < NF; i++) {
		int k = p->fd[i] = q->fd[i];
		if (k >= 0)
			files[k].refs++;
	}
}

void closeall(struct proc *p)
{
	for (int i = 0; i < NF; i++)
		shut(p, i);
	nodes[p->cwd].refs--;
	collect(p->cwd);
	p->cwd = 0;
}

void unproc(int pid)
{
	for (int pass = 0; pass < 2; pass++)
		for (int i = 0; i < ND; i++) {
			int j = names[i].ino;
			if (j && nodes[j].pid == pid && (nodes[j].type == DIR) == pass)
				detach(i);
		}
}

int procdir(int pid)
{
	char s[16] = { 0 };
	struct buf b = { s, 0, 15 };
	num(&b, pid);
	int dir = create(procroot, s, DIR, 0555, 0, pid);
	if (dir < 0)
		return -1;
	for (int i = 0; pnames[i]; i++)
		if (create(dir, pnames[i], INFO, 0400, i, pid) < 0) {
			unproc(pid);
			return -1;
		}
	return 0;
}

static int pipefd(uint a)
{
	if (!valid(a, 8, 1))
		return -1;
	int i;
	for (i = 2; i < NN && nodes[i].type; i++);
	if (i == NN)
		return -1;
	struct inode *n = nodes + i;
	n->type = FIFO;
	n->pages[0] = (void *)page();
	if (!n->pages[0]) {
		n->type = 0;
		return -1;
	}
	int r = opened(i, RD);
	if (r < 0) {
		collect(i);
		return -1;
	}
	int w = opened(i, WR);
	if (w < 0) {
		shut(cur, r);
		return -1;
	}
	((int *)a)[0] = r;
	((int *)a)[1] = w;
	return 0;
}

static int transfer(struct file *f, int wr, char *d, uint size)
{
	struct inode *n = nodes + f->node;
	if ((wr && (f->flags & 3) == RD) || (!wr && (f->flags & 3) == WR) || n->type == DIR)
		return -1;
	if (!size)
		return 0;
	if(n->type==NET){
 int id=n->aux;if(id>=NEND&&(id-NEND)%NFIELDS==NDATA)return netio(id,f->slot,wr,d,size,&f->pos);
 if(wr){int result=netio(id,f->slot,wr,d,size,&f->pos);if(result>=0){if(f->snap)release(f->snap);f->snap=0;f->pos=0;}return result;}
 if(!f->snap){f->snap=(void*)page();if(!f->snap)return -1;int off=0;f->size=netio(id,f->slot,0,f->snap,PAGE,&off);if(f->size<0){release(f->snap);f->snap=0;return -1;}}
 uint remain=f->size-f->pos;if(size>remain)size=remain;memcpy(d,f->snap+f->pos,size);f->pos+=size;return size;
 }
	if (n->type == FIFO) {
		int peers = 0;
		for (int i = 0; i < NOPEN; i++)
			if (files[i].refs && files[i].node == f->node
			    && (files[i].flags & 3) != (f->flags & 3))
				peers++;
		if (wr && !peers)
			return -1;
		uint m = wr ? PAGE - n->size : (uint)n->size;
		if (!m)
			return peers ? retry() : 0;
		if (size > m)
			size = m;
        /* Ring transfer needs at most two contiguous copies. */
        uint pos=wr?(n->aux+n->size)%PAGE:(uint)n->aux;
        uint first=PAGE-pos;if(first>size)first=size;
        char *buf=(char*)n->pages[0];
        if(wr){memcpy(buf+pos,d,first);if(size>first)memcpy(buf,d+first,size-first);n->size+=size;}
        else{memcpy(d,buf+pos,first);if(size>first)memcpy(d+first,buf,size-first);n->aux=(pos+size)%PAGE;n->size-=size;}
		wakeio();
		return size;
	}
	if (n->type == DEV) {
		int id = n->aux;
		if(id==6)return wr?displaywrite(d,size):-1;
		if(id==7)return wr?-1:mouseread(d,size);
		if(id==8){if(!wr||graphics)return -1;for(uint j=0;j<size;j++)vgaconsole(d[j]);return size;}
		if (id == 5) {
			if (!wr || size != 4 || d[0] != 's' || d[1] != 'y' || d[2] != 'n'
			    || d[3] != 'c')
				return -1;
			return commit() < 0 ? -1 : 4;
		}
		if (wr) {
			if (id == 3)
				return -1;
			if (id == 0 || id == 4) {
				/* At 115200 baud, 64 bytes take under one nominal PIT tick.
				 * Let long writes return to ring 3 between chunks. */
				if (size > 64)
					size = 64;
				for (uint j = 0; j < size; j++) {
					if (id == 4 && !serial_available)
						return j ? (int)j : -1;
					console(d[j], id == 4);
					if (id == 4 && !serial_available)
						return j ? (int)j : -1;
				}
			}
			return size;
		}
		if (id == 1)
			return 0;
		if (id == 2) {
			memset(d, 0, size);
			return size;
		}
		int c = input(id);
		if (c < 0) {
			if (id == 4 && !serial_available)
				return -1;
			int rc = retry();
			if (id != 3 && serial_available)
				cur->wakeio = 2;
			return rc;
		}
		d[0] = c;
        uint done=1;if(id==3)while(done<size&&inputready(3)){
            c=input(3);if(c<0)break;d[done++]=c;
        }
		return done;
	}
	if (n->type == INFO) {
		if (wr && n->aux == 21 && !n->pid) {
#ifdef MINIXEL_PANIC_TEST
            if (size == 5 && !memcmp(d, "panic", 5))
                panic("Manual kernel panic requested");
#endif
if(size==4&&d[0]=='h'&&d[1]=='a'&&d[2]=='l'&&d[3]=='t'){for(;;)asm volatile("cli;hlt");}if(size==6&&!memcmp(d,"reboot",6)){for(int i=0;i<100000;i++)if(!(in(0x64)&2)){out(0x64,0xfe);break;}}return -1;}
		if (wr)
			return n->pid == 0 && n->aux == 14 ? control(d, size) : -1;
		uint m = f->size - f->pos;
		if (size > m)
			size = m;
		memcpy(d, f->snap + f->pos, size);
		f->pos += size;
		return size;
	}
	if (!wr) {
		int m = contents(f->node, f->pos, d, size);
		if (m < 0)
			return -1;
		f->pos += m;
		return m;
	}
	if (f->flags & APPEND)
		f->pos = n->size;
	uint done = 0;
	while (done < size) {
		uint j = f->pos / PAGE, k = f->pos % PAGE, m = PAGE - k;
		if (j >= PAGES)
			break;
		if (m > size - done)
			m = size - done;
		if (!n->pages[j]) {
			uchar *p = (void *)page();
			if (!p)
				break;
			contents(f->node, j * PAGE, p, PAGE);
			n->pages[j] = p;
		}
		memcpy(n->pages[j] + k, d + done, m);
		done += m;
		f->pos += m;
		if (f->pos > n->size)
			n->size = f->pos;
	}
	return done ? (int)done : -1;
}

void fdinfo(struct buf *b, struct proc *p)
{
	for (int i = 0; i < NF; i++)
		if (p->fd[i] >= 0) {
			num(b, i);
			word(b, " inode ");
			num(b, files[p->fd[i]].node);
			word(b, " offset ");
			num(b, files[p->fd[i]].pos);
			word(b, "\n");
		}
}

void fsstats(struct buf *b)
{
	int n = 0, o = 0, blocks = 0;
	uint bytes = 0;
	for (int i = 1; i < NN; i++) {
		n += !!nodes[i].type;
		if (nodes[i].type == REG) {
			bytes += nodes[i].size;
			for (int j = 0; j < PAGES; j++)
				blocks += !!nodes[i].pages[j];
		}
	} for (int i = 0; i < NOPEN; i++)
		o += !!files[i].refs;
	uint pipes=0;for(int j=1;j<NN;j++)pipes+=nodes[j].type==FIFO;field(b,"pipes",pipes);
 field(b, "inodes", n);
	field(b, "open_files", o);
	field(b, "inode_capacity", NN - 1);
	field(b, "regular_bytes", bytes);
	field(b, "regular_ram_pages", blocks);
	field(b, "available_pages", usable - used);
	field(b, "page_size", PAGE);
}

int fsop(int op, uint a, uint b, uint c)
{
	char path[PATH], last[32], other[PATH];
	int d=0, i, e;
	if(op==READY){if(a>=NF||cur->fd[a]<0)return -1;struct file*f=files+cur->fd[a];struct inode*n=nodes+f->node;
 if((b!=RD&&b!=WR)||(b==RD&&(f->flags&3)==WR)||(b==WR&&(f->flags&3)==RD))return -1;
 if(n->type==FIFO){
  int peer=0;for(int j=0;j<NOPEN;j++)if(files[j].refs&&files[j].node==f->node&&(files[j].flags&3)==(b==WR?RD:WR)){peer=1;break;}
  return b==WR?(!peer||(uint)n->size<PAGE):(!peer||n->size>0);
 }
 if(b==RD&&n->type==DEV&&(n->aux==0||n->aux==3||n->aux==4||n->aux==7))return inputready(n->aux);
 return 1;}
 if(op==ISATTY)return a<NF&&cur->fd[a]>=0&&files[cur->fd[a]].node==cons;
	if (op == PIPE)
		return pipefd(a);
	if (op == GETCWD) {
		char rev[PATH];
		int at = PATH - 1;
		rev[at] = 0;
		i = cur->cwd;
		for (int depth = 0; i != 1; depth++) {
			if (i < 1 || i >= NN || depth >= ND)
				return -1;
			for (e = 0; e < ND && names[e].ino != i; e++);
			if (e == ND)
				return -1;
			int l = len(names[e].name);
			if (at < l + 1)
				return -1;
			at -= l;
			memcpy(rev + at, names[e].name, l);
			rev[--at] = '/';
			i = names[e].dir;
		}
		if (at == PATH - 1)
			rev[--at] = '/';
		uint l = PATH - at;
		if (l > b || !valid(a, l, 1))
			return -1;
		memcpy((void *)a, rev + at, l);
		return 0;
	}
	if (op == READ || op == WRITE || op == CLOSE || op == DUP || op == READDIR) {
		if (a >= NF || cur->fd[a] < 0)
			return -1;
		struct file *f = &files[cur->fd[a]];
		if (op == CLOSE) {
			shut(cur, a);
			return 0;
		}
		if (op == DUP) {
			int j = (int)b == -1 ? fdslot(0) : (int)b;
			if (j < 0 || j >= NF)
				return -1;
			if (j != (int)a) {
				shut(cur, j);
				cur->fd[j] = cur->fd[a];
				f->refs++;
			}
			return j;
		}
		if (op == READDIR) {
			if (!valid(b, sizeof(struct dirent), 1) || nodes[f->node].type != DIR)
				return -1;
			while (f->pos < ND) {
				struct dent *en = names + f->pos++;
				if (en->ino && en->dir == f->node) {
					copy((char *)b, en->name, 32);
					return 1;
				}
			}
			return 0;
		}
		if (c > 0x400000 || !valid(b, c, op == READ))
			return -1;
		return transfer(f, op == WRITE, (char *)b, c);
	}
	if (ustr(a, path, PATH) < 0)
		return -1;
	i = lookup(path);
	if (op == OPEN) {
		if ((b & ~31) || (b & 3) == 3 || ((b & (TRUNC | APPEND)) && !(b & 3)))
			return -1;
		int newfile=0;
		if (i < 0 && (b & CREATE)) {
			d = walk(path, 1, last);
			if (d < 1 || !(nodes[d].mode & 0200))
				return -1;
			i = create(d, last, REG, 0644, 0, 0);newfile=i>0;
		}
		if (i < 1)
			return -1;
		struct inode *n = nodes + i;
		if ((b & 3) != WR && !(n->mode & 0400))
			return -1;
		if ((b & 3) != RD && (!(n->mode & 0200) || n->type == DIR))
			return -1;
		int fd = opened(i, b);if(fd<0&&newfile)detach(entry(d,last));
		if (fd >= 0 && (b & TRUNC) && n->type == REG)
			clear(i);
		return fd;
	}
	if (op == MKDIR) {
		d = walk(path, 1, last);
		return d > 0 && (nodes[d].mode & 0200)
		    && create(d, last, DIR, 0755, 0, 0) > 0 ? 0 : -1;
	}
	if (i < 1)
		return -1;
	struct inode *n = nodes + i;
	if (op == CHDIR) {
		if (n->type != DIR || !(n->mode & 0100))
			return -1;
		int old = cur->cwd;
		n->refs++;
		cur->cwd = i;
		nodes[old].refs--;
		collect(old);
		return 0;
	}
	if (op == STAT) {
		if (!valid(b, sizeof(struct stat), 1))
			return -1;
		*(struct stat *)b = (struct stat) { n->type, n->mode, n->size, n->links, i };
		return 0;
	}
	if (op == CHMOD) {
		if (n->type != REG || b > 0777)
			return -1;
		n->mode = b;
		return 0;
	}
	if (op == LINK) {
		if (n->type != REG || ustr(b, other, PATH) < 0)
			return -1;
		d = walk(other, 1, last);
		return d > 0 && (nodes[d].mode & 0200) && attach(d, i, last) > 0 ? 0 : -1;
	}
	if (op == UNLINK || op == RMDIR) {
		d = walk(path, 1, last);
		if (d < 1 || !(nodes[d].mode & 0200) || (e = entry(d, last)) < 0 || names[e].ino != i)
			return -1;
		if (op == RMDIR) {
			if (n->type != DIR || n->refs)
				return -1;
			for (int j = 0; j < ND; j++)
				if (names[j].ino && names[j].dir == i)
					return -1;
		} else if (n->type == DIR)
			return -1;
		detach(e);
		return 0;
	}
	return -1;
}

struct saved {
	ushort id, dir, mode, type;
	uint size;
	char name[32];
};
static ushort savedid[NN];
static uchar savedent[ND];
int snapshot(int saving)
{
	char data[256];
	int home = lookup("/home");
	if (home < 1)
		return -1;
	memset(savedid, 0, sizeof(savedid));
	memset(savedent, 0, sizeof(savedent));
	struct saved rec = { 0 };
	uint next = 2;
	if (saving) {
		savedid[home] = 1;
		int changed;
		do {
			changed = 0;
			for (int e = 0; e < ND; e++) {
				struct dent *d = names + e;
				if (!d->ino || !savedid[d->dir] || savedent[e])
					continue;
				struct inode *n = nodes + d->ino;
				if (n->type != REG && n->type != DIR)
					return -1;
				memset(&rec, 0, sizeof(rec));
				rec.dir = savedid[d->dir];
				copy(rec.name, d->name, 32);
				if (savedid[d->ino]) {
					rec.id = savedid[d->ino];
				} else {
					rec.id = savedid[d->ino] = next++;
					rec.type = n->type;
					rec.mode = n->mode;
					rec.size = n->size;
				}
				if (storageio(&rec, sizeof(rec)) < 0)
					return -1;
				for (uint off = 0; off < rec.size;) {
					uint m = rec.size - off;
					if (m > sizeof(data))
						m = sizeof(data);
					if (contents(d->ino, off, data, m) != (int)m
					    || storageio(data, m) < 0)
						return -1;
					off += m;
				}
				changed = savedent[e] = 1;
			}
		} while (changed);
		memset(&rec, 0, sizeof(rec));
		return storageio(&rec, sizeof(rec));
	}
	savedid[1] = home;
	for (int k = 0; k <= ND; k++) {
		if (storageio(&rec, sizeof(rec)) < 0)
			break;
		if (!rec.id) {
			extern int storagefinished(void);
			if (storagefinished())
				return 0;
			break;
		}
		if (rec.id >= NN || rec.dir >= next || !rec.dir
		    || nodes[savedid[rec.dir]].type != DIR || rec.mode > 0777 || rec.name[31]
		    || !*rec.name)
			break;
		int slash = 0;
		for (char *s = rec.name; *s; s++)
			slash |= *s == '/';
		if (slash)
			break;
		int d = savedid[rec.dir], i;
		if (!rec.type) {
			if (rec.id >= next || nodes[savedid[rec.id]].type != REG || rec.size
			    || attach(d, savedid[rec.id], rec.name) < 0)
				break;
			i = savedid[rec.id];
		} else {
			if (rec.id != next || rec.size > PAGES * PAGE
			    || (rec.type != REG && rec.type != DIR) || (rec.type == DIR
									&& rec.size))
				break;
			i = create(d, rec.name, rec.type, rec.mode, 0, 0);
			if (i < 0)
				break;
			savedid[next++] = i;
		}
		int e = entry(d, rec.name);
		savedent[e] = 1;
		for (uint off = 0; off < rec.size;) {
			uint m = rec.size - off;
			if (m > PAGE)
				m = PAGE;
			uchar *p = (void *)page();
			if (!p)
				goto bad;
			nodes[i].pages[off / PAGE] = p;
			if (storageio(p, m) < 0)
				goto bad;
			off += m;
			nodes[i].size = off;
		}
	}
      bad:for (int e = 0; e < ND; e++)
		if (savedent[e])
			detach(e);
	return -1;
}

void storedevice(void)
{
	if (mounted && create(lookup("/dev"), "storectl", DEV, 0200, 5, 0) < 0)
		panic("storage device");
}
static int protocols[3],connectiondirs[NETSLOTS];
static const char*endpointnames[]={"ctl","data","local","remote","status"};
int netdir(int slot,int kind,int opening){
 if(slot<0||slot>=NETSLOTS||kind<NTCP||kind>NICMP)return -1;
 int parent=protocols[kind-NTCP];char label[2]={(char)('0'+slot),0};
 if(opening){int dir=create(parent,label,DIR,0555,0,0);if(dir<0)return -1;connectiondirs[slot]=dir;
 for(int j=0;j<NFIELDS;j++)if(create(dir,endpointnames[j],NET,j<2?0600:0400,NEND+slot*NFIELDS+j,0)<0){netdir(slot,kind,0);return -1;}
 return 0;}
 for(int e=0;e<ND;e++)if(names[e].ino&&names[e].dir==connectiondirs[slot])detach(e);
 int e=entry(parent,label);if(e>=0)detach(e);connectiondirs[slot]=0;return 0;
}
void networkfiles(void){
 if(!ethernet)return;
 int root=add("/net",DIR,0555,0),eth=create(root,"ether0",DIR,0555,0,0);
 const char*names[]={"addr","status","stats","ip","route","dns"};
 for(int i=0;i<6;i++)create(i<3?eth:root,names[i],NET,i<3?0400:0600,NADDR+i,0);
 create(eth,"type",NET,0400,NTYPE,0);
 for(int i=3;i<6;i++)create(eth,names[i],NET,0600,NADDR+i,0);
 const char*proto[]={"tcp","udp","icmp"};
 for(int i=0;i<3;i++){protocols[i]=create(root,proto[i],DIR,0555,0,0);create(protocols[i],"clone",NET,0400,NTCP+i,0);}
}
