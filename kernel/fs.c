#include "k.h"
#define NN 1024
#define ND 1400
#define PAGES 8192u
#define DIRECT 32u
#define INDIRECT 8u
struct inode {
	int type, mode, links, refs, aux, pid, size;
    uint uid, gid;
	const uchar *rom;
	uint romsize;
	uchar *pages[DIRECT];
	uchar **indirect[INDIRECT];
};
struct dent {
	int ino, dir;
	char name[32];
};
struct file {
	int refs, node, flags, pos, size, slot, lock;
	char *snap;
};
static struct inode nodes[NN];
static struct dent names[ND];
static struct file files[NOPEN];
#define NPTY 8
struct ptyqueue { uint head, count; };
struct pty { int node, master, sid, fg, eof; uint ready; struct ptyqueue q[2]; struct mxtermios term; struct mxwinsize win; };
static struct pty ptys[NPTY];
static int procroot, cons, ptsdir;
const char *knames[] =
    { "version", "arch", "hostname", "boot", "cpu", "uptime", "memory", "frames", "scheduler",
"interrupts", "syscalls", "devices", "files", "trace", "tracectl", "storage", "limits", "", "identity", "tracesummary","rtc","power","heap",0 };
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


/* 32 direct pages preserve small-file/pipe cost. Indirect pages are allocated
 * only when needed; holes have no backing frame. A 32 MiB file needs at most
 * eight 4 KiB indirect tables. */
static uchar *filepage(struct inode *n, uint j)
{
    if (j >= PAGES) return 0;
    if (j < DIRECT) return n->pages[j];
    j -= DIRECT;
    uchar **table = n->indirect[j/1024];
    return table ? table[j%1024] : 0;
}
static int putpage(struct inode *n, uint j, uchar *p)
{
    if (j >= PAGES || !p || filepage(n,j)) return -1;
    if (j < DIRECT) { n->pages[j]=p; return 0; }
    j -= DIRECT;
    uchar **table = n->indirect[j/1024];
    if (!table) {
        table = (void *)page();
        if (!table) return -1;
        n->indirect[j/1024] = table;
    }
    table[j%1024]=p;
    return 0;
}
static void clearpages(struct inode *n)
{
    for (uint j=0;j<DIRECT;j++) if (n->pages[j]) {
        release(n->pages[j]); n->pages[j]=0;
    }
    for (uint i=0;i<INDIRECT;i++) if (n->indirect[i]) {
        uchar **t=n->indirect[i];
        for (uint j=0;j<1024;j++) if(t[j]) release(t[j]);
        release(t); n->indirect[i]=0;
    }
}
/* Truncate without allocating; discard ROM tail and resident pages so a
 * later extension cannot expose old data. Descriptor offsets are untouched. */
static int resizefile(struct inode *n, uint length)
{
    if(n->type!=REG || length>PAGES*PAGE)return -22;
    if(length<(uint)n->size){
        uint keep=(length+PAGE-1)/PAGE;
        for(uint j=keep;j<DIRECT;j++)if(n->pages[j]){release(n->pages[j]);n->pages[j]=0;}
        for(uint i=0;i<INDIRECT;i++)if(n->indirect[i]){
            uchar **t=n->indirect[i];uint occupied=0;
            for(uint j=0;j<1024;j++)if(t[j]){
                if(DIRECT+i*1024+j>=keep){release(t[j]);t[j]=0;}else occupied++;
            }
            if(!occupied){release(t);n->indirect[i]=0;}
        }
        if(length%PAGE){uchar *p=filepage(n,length/PAGE);if(p)memset(p+length%PAGE,0,PAGE-length%PAGE);}
        if(n->romsize>length)n->romsize=length;
        if(!n->romsize)n->rom=0;
    }
    n->size=length;
    return 0;
}
static uint countpages(struct inode *n)
{
    uint k=0;
    for(uint j=0;j<DIRECT;j++) k+=!!n->pages[j];
    for(uint i=0;i<INDIRECT;i++) if(n->indirect[i])
        for(uint j=0;j<1024;j++) k+=!!n->indirect[i][j];
    return k;
}

static void clear(int i)
{
	struct inode *n = nodes + i;
	clearpages(n);
	n->rom = 0;
	n->romsize = 0;
	n->size = 0;
}

static void collect(int i)
{
	if (!nodes[i].refs && !nodes[i].links) {
        if(nodes[i].type==PTY)memset(ptys+nodes[i].aux,0,sizeof(struct pty));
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

/* Preserve historical owner-bit policy for UID 0; other identities use
 * the owner/group/other class, never their union. */
static int permitted(const struct inode *n,uint mask)
{
    uint shift=6;
    if(cur && cur->uid && cur->uid!=n->uid){
        shift=cur->gid==n->gid?3:0;
        for(uint i=0;i<cur->ngroups;i++)if(cur->groups[i]==n->gid){shift=3;break;}
    }
    return (((uint)n->mode>>shift)&mask)==mask;
}
/* Sticky directories: deletion/replacement requires directory or inode ownership. */
static int mayremove(int dir,int ino)
{
    return !(nodes[dir].mode&01000)||!cur||!cur->uid||cur->uid==nodes[dir].uid||cur->uid==nodes[ino].uid;
}
/* Bounded, iterative symlink resolution. A relative target is resolved
 * from the containing directory, not the caller's working directory.
 * mode: 0 follow, 1 parent of named entry, 2 nofollow final, 3 parent
 * after following existing final symlinks (for O_CREAT). */
static int walkat(int base,const char *s,int mode,char *last)
{
    char path[PATH],expanded[PATH];int hops=0;
    if(!*s)return -2;
    if(len(s)>=PATH)return -36;
    copy(path,s,PATH);s=path;
    int dir=*s=='/'?1:base;
    while(*s){
        while(*s=='/')s++;
        if(!*s)break;
        char part[32];int n=0;
        while(*s&&*s!='/'){if(n==31)return -36;part[n++]=*s++;}part[n]=0;
        if(dir<1||dir>=NN||nodes[dir].type!=DIR)return -20;
        if(!permitted(nodes+dir,1))return -13;
        if(mode==1&&!*s){if(eq(part,".")||eq(part,".."))return -22;copy(last,part,32);return dir;}
        if(eq(part,"."))continue;
        if(eq(part,"..")){dir=parent(dir);if(!dir)return -2;continue;}
        if(dir==procroot&&cur&&eq(part,"self")){struct buf b={part,0,31};num(&b,cur->pid);part[b.n]=0;}
        int e=entry(dir,part);
        if(e<0){if(mode==3&&!*s){copy(last,part,32);return dir;}return -2;}
        int ino=names[e].ino;struct inode*nptr=nodes+ino;
        if(nptr->type==LNK&&(mode!=2||*s)){
            uint n=nptr->size,tail=len(s);
            if(++hops>16)return -40;
            if(!n||!nptr->pages[0])return -2;
            if(n>=PATH||n+tail>=PATH)return -36;
            memcpy(expanded,nptr->pages[0],n);memcpy(expanded+n,s,tail+1);
            if(expanded[0]=='/')dir=1;
            memcpy(path,expanded,n+tail+1);s=path;continue;
        }
        if(mode==3&&!*s){copy(last,part,32);return dir;}
        dir=ino;
        if(*s&&nodes[dir].type!=DIR)return -20;
    }
    return mode==1||mode==3?-22:dir;
}
static int walk(const char *s,int wantparent,char *last)
{return walkat(cur?cur->cwd:0,s,wantparent,last);}
int lookup(const char *s){return walk(s,0,0);}
static int newlink(int base,const char *name,const char *target)
{
    char last[32];int d=walkat(base,name,1,last);uint n=len(target);
    if(!n)return -2;
    if(n>=PATH)return -36;
    if(d<1)return d;
    if(!permitted(nodes+d,3))return -13;
    if(entry(d,last)>=0)return -17;
    int i=create(d,last,LNK,0777,0,0);if(i<0)return -28;
    struct inode *node=nodes+i;node->pages[0]=(void*)page();
    if(!node->pages[0]){detach(entry(d,last));return -12;}
    memcpy(node->pages[0],target,n);node->size=n;node->uid=cur->uid;node->gid=cur->gid;return 0;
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
	    { "/bin", "/dev", "/etc", "/home", "/kern", "/proc", "/tmp", "/usr", "/usr/share", "/usr/share/fonts",
   "/usr/share/misc", "/usr/share/man", "/usr/include", "/usr/include/sys", "/usr/lib", 0 };
	for (int i = 0; dirs[i]; i++)
		if (add(dirs[i], DIR, 0755, 0) < 0)
			panic("root directory");
	int dev = lookup("/dev"), kern = lookup("/kern");
    nodes[lookup("/tmp")].mode=01777;
	procroot = lookup("/proc");
    ptsdir=create(dev,"pts",DIR,0555,0,0);if(ptsdir<0)panic("pty directory");
	const char *ds[] = { "cons", "null", "zero", "kbd", "serial", "vga" };
	for (int i = 0; i < 6; i++) {
		if (i == 3 && !kbd_available)
			continue;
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
        if (*knames[i])
		if (create(kern, knames[i], INFO, (i == 14 || i==15 || i==21) ? 0600 : 0400, i, 0) < 0)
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
    if(i<1||i>=NN||(nodes[i].type!=REG&&nodes[i].type!=LNK)) return -1;
    struct inode *f=nodes+i;
    if(off >= (uint)f->size) return 0;
    if(n > (uint)f->size-off) n=f->size-off;
    uint total=n;
    while(n){
        uint j=off/PAGE,k=off%PAGE,m=PAGE-k;
        if(m>n)m=n;
        uchar *p=filepage(f,j);
        if(p)memcpy(d,p+k,m);
        else {
            uint r=f->rom&&off<f->romsize?f->romsize-off:0;
            if(r>m)r=m;
            if(r)memcpy(d,f->rom+off,r);
            memset((char*)d+r,0,m-r);
        }
        off+=m;d=(char*)d+m;n-=m;
    }
    return total;
}


int executable(int i)
{
	return i > 0 && i < NN && nodes[i].type == REG && permitted(nodes+i,1);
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
		return -24;
	for (int i = 0; i < NOPEN; i++)
		if (!files[i].refs) {
			struct file *f = &files[i];
			*f = (struct file) {.refs = 1,.node = node,.flags = flags & ~CLOEXEC };
			struct inode *n = nodes + node;
			if(n->type==DEV&&n->aux==6&&displayopen()<0){f->refs=0;return -1;}
			if (n->type == INFO && n->pid && cur->uid) {
                int allowed=0;for(int j=0;j<NP;j++)if(procs[j].state && procs[j].pid==n->pid && procs[j].uid==cur->uid)allowed=1;
                if(!allowed){f->refs=0;return -1;}
            }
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
            cur->cloexec &= ~(1u<<fd);if(flags&CLOEXEC)cur->cloexec|=1u<<fd;
			return fd;
		}
	return -1;
}

static void shut(struct proc *p, int fd)
{
	int k = p->fd[fd];
	if (k < 0)
		return;
	p->fd[fd] = -1; p->cloexec &= ~(1u<<fd);
	struct file *f = files + k;
	if (!--f->refs) {
		if (f->snap)
			release(f->snap);
		if(nodes[f->node].type==DEV&&nodes[f->node].aux==6)displayclose();
        if(nodes[f->node].type==PTY && f->slot==1){
            struct pty *p=ptys+nodes[f->node].aux;p->master=0;
            if(p->sid){int sid=p->sid,fg=p->fg;p->sid=p->fg=0;ttysignal_session(sid,fg,1);ttysignal_session(sid,fg,18);}
            for(int j=0;j<ND;j++)if(names[j].ino==f->node&&names[j].dir==ptsdir){detach(j);break;}
        }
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
	p->cwd = q->cwd;p->cloexec=q->cloexec;
	nodes[p->cwd].refs++;
	for (int i = 0; i < NF; i++) {
		int k = p->fd[i] = q->fd[i];
		if (k >= 0)
			files[k].refs++;
	}
}

void closeexec(struct proc *p){for(int i=0;i<NF;i++)if(p->cloexec&(1u<<i))shut(p,i);}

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

/* One physical controlling console, initially legacy raw mode. WM keyboard
 * and serial devices are deliberately separate from this line discipline. */
#define TCANON 1u
#define TECHO 2u
#define TSIG 4u
#define TTOSTOP 8u
#define TQ 256
static struct mxtermios term={0,0,0,0,{3,28,8,21,4,1,0,26},115200,115200};
static uchar ttybuf[TQ];
static int ttylen,ttypos,ttyline,ttyeof,ttyfg=1;
static int ttybackground(void){return cur->sid!=1||cur->pgid!=ttyfg;}
static void ttyclear(void){ttylen=ttypos=ttyline=ttyeof=0;}
static void ttyecho(int c){if(term.lflag&TECHO)console(c,0);}
static int ttypump(void)
{
    if(ttyline||ttyeof)return 1;
    if(!(term.lflag&(TCANON|TECHO|TSIG)))return inputready(0);
    for(int j=0;j<TQ;j++){
        int c=input(0);if(c<0)break;
        if(term.lflag&TSIG){int sig=0;if(term.cc[0]&&c==term.cc[0])sig=2;else if(term.cc[1]&&c==term.cc[1])sig=3;else if(term.cc[7]&&c==term.cc[7])sig=20;
            if(sig){ttyclear();ttysignal(ttyfg,sig);break;}}
        if(!(term.lflag&TCANON)){ttybuf[0]=c;ttylen=ttyline=1;ttyecho(c);return 1;}
        if(term.cc[2]&&c==term.cc[2]){if(ttylen){ttylen--;if(term.lflag&TECHO){console(8,0);console(' ',0);console(8,0);}}continue;}
        if(term.cc[3]&&c==term.cc[3]){while(ttylen){ttylen--;if(term.lflag&TECHO){console(8,0);console(' ',0);console(8,0);}}continue;}
        if(term.cc[4]&&c==term.cc[4]){if(ttylen)ttyline=1;else ttyeof=1;return 1;}
        if(c=='\n'){ttybuf[ttylen++]=c;ttyline=1;ttyecho(c);return 1;}
        if(ttylen<TQ-1){ttybuf[ttylen++]=c;ttyecho(c);}
    }
    return ttyline||ttyeof;
}
static int ttyready(void){return !((term.lflag&TSIG)&&ttybackground())&&ttypump();}
static int ttyread(char*d,uint size)
{
    if((term.lflag&TSIG)&&ttybackground()){
        if(cur->sid!=1 || cur->pid==1 || cur->sigaction[21].handler==1 || (cur->sigmask&(1u<<20)))return -5;
        ttysignal(cur->pgid,21);return -4;
    }
    if(!ttyready())return -1;
    if(ttyeof){ttyclear();return 0;}
    if(ttyline){uint n=ttylen-ttypos;if(n>size)n=size;memcpy(d,ttybuf+ttypos,n);ttypos+=n;if(ttypos==ttylen)ttyclear();return n;}
    int c=input(0);if(c<0)return -1;d[0]=c;return 1;
}
static int ttyop(int op,uint fd,uint a,uint b)
{
    if(fd>=NF||cur->fd[fd]<0||files[cur->fd[fd]].node!=cons)return -25;
    if(op==TTYGET){if(!valid(a,sizeof(term),1))return -22;*(struct mxtermios*)a=term;return 0;}
    if(cur->sid!=1)return -25;
    if(op==TTYGETPGRP)return ttyfg;
    if(op==TTYSETPGRP){if(!a||a>2147483647u)return -22;for(int i=0;i<NP;i++)if(procs[i].state&&procs[i].state!=ZOMBIE&&procs[i].sid==1&&(uint)procs[i].pgid==a){ttyfg=a;wakeio();return 0;}return -22;}
    if(op!=TTYSET||b>2||!valid(a,sizeof(term),0))return -22;
    struct mxtermios next=*(struct mxtermios*)a;
    if(next.iflag||next.oflag||next.cflag||next.lflag&~15u||next.cc[5]!=1||next.cc[6]||next.ispeed!=115200||next.ospeed!=115200)return -22;
    if(b==2||((term.lflag^next.lflag)&TCANON)){ttyclear();if(b==2)for(int j=0;j<TQ&&input(0)>=0;j++);}
    term=next;wakeio();return 0;
}

/* Anonymous master and named slave. Bounded duplex rings; canonical input
 * commits one record at a time. Session attachment is explicit. */
static int ptypeer(struct file *f)
{
    for(int j=0;j<NOPEN;j++)if(files[j].refs&&files[j].node==f->node&&files[j].slot!=f->slot)return 1;
    return 0;
}
static void ptyput(struct ptyqueue*q,char*ring,int c){ring[(q->head+q->count)%PAGE]=c;q->count++;}
static int ptybg(struct pty*p,int sig)
{
    if(!p->sid||cur->sid!=p->sid||cur->pgid==p->fg)return 0;
    if(cur->sigaction[sig].handler==1||(cur->sigmask&(1u<<(sig-1))))return sig==22?0:-5;
    ttysignal_session(p->sid,cur->pgid,sig);return -4;
}
/* Transform input before line editing. -1 means discard CR. */
static int ptymapinput(struct mxtermios *t,int c)
{
    if(c=='\r'){if(t->iflag&MX_IGNCR)return -1;if(t->iflag&MX_ICRNL)return '\n';}
    else if(c=='\n'&&(t->iflag&MX_INLCR))return '\r';
    return c;
}
static int ptyoutputlen(struct mxtermios*t,int c)
{return c=='\n'&&(t->oflag&(MX_OPOST|MX_ONLCR))==(MX_OPOST|MX_ONLCR)?2:1;}
static void ptyoutput(struct mxtermios*t,struct ptyqueue*q,char*ring,int c)
{if(ptyoutputlen(t,c)==2)ptyput(q,ring,'\r');ptyput(q,ring,c);}
/* Return 1 to complete the read, 0 to block without a timer, 2 to
 * block until a deadline. VTIME is in tenths of a second (10 PIT ticks). */
static int ptyreadready(struct file*f,struct pty*p,uint count,uint size)
{
    uint min=p->term.cc[5],time=p->term.cc[6];int file=f-files;
    if(min>size)min=size;
    if(f->flags&NONBLOCK){cur->tty_read_active=0;return !!count;}
    if(count>=min && (min||count||!time)){cur->tty_read_active=0;return 1;}
    if(!time || (min&&!count)){cur->tty_read_active=0;return 0;}
    if(!cur->tty_read_active||cur->tty_read_file!=file||(min&&cur->tty_read_count!=count)){
        cur->tty_read_active=1;cur->tty_read_file=file;cur->tty_read_count=count;
        cur->tty_read_until=ticks+time*10;
    }
    if((int)(ticks-cur->tty_read_until)>=0){cur->tty_read_active=0;return 1;}
    return 2;
}
static int ptyinput(struct file*f,struct pty*p,char*buf,uint size)
{
    struct inode*n=nodes+f->node;struct ptyqueue*q=p->q+1,*out=p->q;
    char*ring=(char*)n->pages[1],*echo=(char*)n->pages[0];uint i=0;int canon=!!(p->term.lflag&TCANON);
    for(;i<size;i++){
        if(canon&&(p->ready||p->eof))break;
        int c=ptymapinput(&p->term,(uchar)buf[i]);if(c<0)continue;
        int sig=0,erase=canon&&p->term.cc[2]&&c==p->term.cc[2],kill=canon&&p->term.cc[3]&&c==p->term.cc[3],eof=canon&&p->term.cc[4]&&c==p->term.cc[4];
        if(p->term.lflag&TSIG){if(p->term.cc[0]&&c==p->term.cc[0])sig=2;else if(p->term.cc[1]&&c==p->term.cc[1])sig=3;else if(p->term.cc[7]&&c==p->term.cc[7])sig=20;}
        if(sig){if(!(p->term.lflag&MX_NOFLSH)){q->head=q->count=p->ready=p->eof=0;out->head=out->count=0;}if(p->sid)ttysignal_session(p->sid,p->fg,sig);continue;}
        uint need=0;if(p->term.lflag&TECHO){if(erase)need=q->count?3:0;else if(kill)need=q->count?ptyoutputlen(&p->term,'\n'):0;else if(!eof)need=ptyoutputlen(&p->term,c);}
        else if(canon&&(p->term.lflag&MX_ECHONL)&&c=='\n'&&!eof)need=ptyoutputlen(&p->term,c);
        if(need>PAGE-out->count)break;
        if(erase){if(q->count)q->count--;if(need){ptyput(out,echo,8);ptyput(out,echo,' ');ptyput(out,echo,8);}continue;}
        if(kill){q->count=0;if(need)ptyoutput(&p->term,out,echo,'\n');continue;}
        if(eof){if(q->count)p->ready=q->count;else p->eof=1;continue;}
        if(canon&&q->count==PAGE-1&&c!='\n')continue; /* reserve terminator */
        if(q->count==PAGE)break;
        ptyput(q,ring,c);if(need)ptyoutput(&p->term,out,echo,c);
        if(canon&&c=='\n')p->ready=q->count;
    }
    if(i){wakeio();return i;}return (f->flags&NONBLOCK)?-11:retry();
}
static int ptytransfer(struct file *f,int wr,char *buf,uint size)
{
    struct inode *n=nodes+f->node;struct pty *p=ptys+n->aux;
    int peer=ptypeer(f),which=wr?f->slot:1-f->slot,canon=!!(p->term.lflag&TCANON);
    struct ptyqueue *q=p->q+which;
    if(!size)return 0;
    if(wr&&!peer)return -5;
    if(!f->slot){int bg=wr?(p->term.lflag&TTOSTOP?ptybg(p,22):0):ptybg(p,21);if(bg)return bg;}
    if(wr&&f->slot&&(p->term.iflag||p->term.lflag&(TCANON|TECHO|TSIG|MX_ECHONL)))return ptyinput(f,p,buf,size);
    if(wr&&!f->slot&&(p->term.oflag&MX_OPOST)){
        uint i=0;char *ring=(char*)n->pages[0];
        for(;i<size;i++){int c=(uchar)buf[i];if((uint)ptyoutputlen(&p->term,c)>PAGE-q->count)break;ptyoutput(&p->term,q,ring,c);}
        if(i){wakeio();return i;}return (f->flags&NONBLOCK)?-11:retry();
    }
    if(!wr&&!f->slot&&!canon&&peer){
        int ready=ptyreadready(f,p,q->count,size);
        if(!ready&&(f->flags&NONBLOCK))return -11;
        if(ready!=1){int rc=retry();if(ready==2&&rc!=-4)cur->wakeio=5;else if(rc==-4)cur->tty_read_active=0;return rc;}
        if(!q->count)return 0;
    }
    if(!wr&&(!peer||canon||f->slot))cur->tty_read_active=0;
    if(!wr&&!f->slot&&canon&&p->eof){p->eof=0;wakeio();return 0;}
    uint m=wr?PAGE-q->count:q->count;
    if(!wr&&!f->slot&&canon&&peer)m=p->ready;
    if(!m){if(!peer&&!wr)return 0;return (f->flags&NONBLOCK)?-11:retry();}
    if(size>m)size=m;
    uint at=wr?(q->head+q->count)%PAGE:q->head,first=PAGE-at;
    if(first>size)first=size;
    char *ring=(char*)n->pages[which];
    if(wr){memcpy(ring+at,buf,first);if(size>first)memcpy(ring,buf+first,size-first);q->count+=size;}
    else{memcpy(buf,ring+at,first);if(size>first)memcpy(buf+first,ring,size-first);q->head=(at+size)%PAGE;q->count-=size;if(!f->slot&&canon)p->ready=p->ready>size?p->ready-size:0;}
    wakeio();return size;
}
static int ptyevents(struct file *f,int events)
{
    struct pty *p=ptys+nodes[f->node].aux;int peer=ptypeer(f),out=0,canon=!!(p->term.lflag&TCANON);
    if(!peer)out|=MPOLLHUP;
    int readable=p->q[1-f->slot].count!=0;
    if(!f->slot&&canon&&peer)readable=p->ready||p->eof;
    else if(!f->slot&&peer&&!(f->flags&NONBLOCK)&&!p->term.cc[6]&&p->term.cc[5]>1)readable=p->q[1].count>=p->term.cc[5];
    int writable=p->q[f->slot].count<PAGE;
    if(f->slot&&canon&&(p->ready||p->eof))writable=0;
    if(f->slot&&(p->term.lflag&TECHO)&&p->q[0].count==PAGE)writable=0;
    if((f->flags&3)!=WR&&(events&MPOLLIN)&&readable)out|=MPOLLIN;
    if((f->flags&3)!=RD&&(events&MPOLLOUT)&&peer&&writable)out|=MPOLLOUT;
    return out;
}
static int ptyopen(uint addr,uint name,uint cap)
{
    if(!valid(addr,8,1)||(name&&(cap<11||!valid(name,11,1))))return -22;
    /* Avoid output aliasing; never modify user buffers until all allocation succeeds. */
    if(name&&addr<name+11&&name<addr+8)return -22;
    int j;for(j=0;j<NPTY&&ptys[j].node;j++);if(j==NPTY)return -24;
    char tag[2]={'0'+j,0};
    int i=create(ptsdir,tag,PTY,0600,j,0);if(i<0)return -12;
    struct inode *n=nodes+i;struct pty *p=ptys+j;p->node=i;p->master=1;
    n->uid=cur->uid;n->gid=cur->gid;p->term=term;p->term.iflag=p->term.oflag=p->term.cflag=p->term.lflag=0;p->term.cc[5]=1;p->term.cc[6]=0;
    p->win=(struct mxwinsize){25,80,0,0};
    n->pages[0]=(void*)page();n->pages[1]=(void*)page();
    if(!n->pages[0]||!n->pages[1]){detach(entry(ptsdir,tag));return -12;}
    int m=opened(i,RW);if(m<0){detach(entry(ptsdir,tag));return -24;}
    files[cur->fd[m]].slot=1;
    int s=opened(i,RW);if(s<0){shut(cur,m);return -24;}
    ((int*)addr)[0]=m;((int*)addr)[1]=s;
    if(name){char path[]="/dev/pts/0";path[9]='0'+j;memcpy((void*)name,path,sizeof(path));}
    return 0;
}
static int ttynameop(uint fd,uint addr,uint cap)
{
    if(fd>=NF||cur->fd[fd]<0)return -9;
    struct file *f=files+cur->fd[fd];struct inode*n=nodes+f->node;
    if(f->node==cons){if(cap<10||!valid(addr,10,1))return -34;memcpy((void*)addr,"/dev/cons",10);return 0;}
    if(n->type!=PTY||f->slot||!ptys[n->aux].master)return -25;
    if(cap<11||!valid(addr,11,1))return -34;
    char path[]="/dev/pts/0";path[9]='0'+n->aux;memcpy((void*)addr,path,sizeof(path));return 0;
}
static int ptyctl(int op,uint fd,uint addr,uint arg)
{
    if(fd>=NF||cur->fd[fd]<0)return -25;
    struct file *f=files+cur->fd[fd];struct inode*n=nodes+f->node;
    if(n->type!=PTY)return -25;
    struct pty *p=ptys+n->aux;
    if(op==PTYWIN){
        if(arg==3){if(!f->slot){int bg=ptybg(p,22);if(bg)return bg;}return p->q[0].count&&p->master?retry():0;}
        if(arg==4){if(addr>2)return -22;if(!f->slot){int bg=ptybg(p,22);if(bg)return bg;}
            if(addr!=1){p->q[1]=(struct ptyqueue){0,0};p->ready=p->eof=0;}
            if(addr!=0)p->q[0]=(struct ptyqueue){0,0};
            wakeio();return 0;
        }
        if(arg==2){ /* TIOCSCTTY: no stealing, session leader only */
            if(f->slot||!p->master||cur->pid!=cur->sid||cur->sid==1)return -13;
            if(p->sid&&p->sid!=cur->sid)return -13;
            for(int i=0;i<NPTY;i++)if(ptys+i!=p&&ptys[i].sid==cur->sid)return -13;
            p->sid=cur->sid;p->fg=cur->pgid;return 0;
        }
        if(arg>1||!valid(addr,sizeof(p->win),!arg))return -22;
        if(arg){struct mxwinsize next=*(struct mxwinsize*)addr;
            if(memcmp(&next,&p->win,sizeof(next))){p->win=next;if(p->sid)ttysignal_session(p->sid,p->fg,MX_SIGWINCH);}}
        else *(struct mxwinsize*)addr=p->win;
        return 0;
    }
    if(op==TTYGET){if(!valid(addr,sizeof(p->term),1))return -22;*(struct mxtermios*)addr=p->term;return 0;}
    if(op==TTYGETPGRP)return p->sid&&(f->slot||p->sid==cur->sid)?p->fg:-25;
    if(op==TTYSETPGRP){if(!p->sid||p->sid!=cur->sid)return -25;int bg=ptybg(p,22);if(bg)return bg;
        for(int i=0;i<NP;i++)if(procs[i].state&&procs[i].state!=ZOMBIE&&procs[i].sid==p->sid&&(uint)procs[i].pgid==addr){p->fg=addr;wakeio();return 0;}return -22;}
    if(op!=TTYSET)return -25;
    if(arg>2||!valid(addr,sizeof(p->term),0))return -22;
    struct mxtermios t=*(struct mxtermios*)addr;
    if((t.iflag&~7u)||(t.oflag&~3u)||t.cflag||(t.lflag&~63u)||t.ispeed!=115200||t.ospeed!=115200)return -22;
    if(!f->slot){int bg=ptybg(p,22);if(bg)return bg;}
    if(arg&&p->q[0].count&&p->master)return retry();
    if(arg==2||((p->term.lflag^t.lflag)&TCANON)){p->q[1]=(struct ptyqueue){0,0};p->ready=p->eof=0;}
    p->term=t;
    /* Termios changes invalidate any inter-byte deadline for this slave. */
    for(int i=0;i<NP;i++)if(procs[i].tty_read_active){int k=procs[i].tty_read_file;
        if(k>=0&&k<NOPEN&&files[k].refs&&files[k].node==f->node)procs[i].tty_read_active=0;}
    wakeio();return 0;
}

void ptysessionexit(struct proc *pr){if(pr->pid!=pr->sid)return;for(int i=0;i<NPTY;i++)if(ptys[i].sid==pr->sid){int fg=ptys[i].fg;ptys[i].sid=ptys[i].fg=0;ttysignal_session(pr->sid,fg,1);ttysignal_session(pr->sid,fg,18);}}

static int transfer(struct file *f, int wr, char *d, uint size)
{
	struct inode *n = nodes + f->node;
	if ((wr && (f->flags & 3) == RD) || (!wr && (f->flags & 3) == WR) || n->type == DIR)
		return -1;
	if (!size)
		return 0;
	if(n->type==PTY)return ptytransfer(f,wr,d,size);
	if (n->type == FIFO) {
		int peers = 0;
		for (int i = 0; i < NOPEN; i++)
			if (files[i].refs && files[i].node == f->node
			    && (files[i].flags & 3) != (f->flags & 3))
				peers++;
		if (wr && !peers) {pipesignal();return -32;}
		uint m = wr ? PAGE - n->size : (uint)n->size;
		if (!m || (wr && size<=PAGE && size>m))
            return peers ? ((f->flags&NONBLOCK)?-11:retry()) : 0;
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
            if(cur->uid)return -1;
			if (!wr || size != 4 || d[0] != 's' || d[1] != 'y' || d[2] != 'n'
			    || d[3] != 'c')
				return -1;
			return commit() < 0 ? -1 : 4;
		}
		if (wr) {
            if(id==0&&(term.lflag&TTOSTOP)&&ttybackground()&&cur->sid==1&&cur->pid!=1&&cur->sigaction[22].handler!=1&&!(cur->sigmask&(1u<<21))){ttysignal(cur->pgid,22);return -4;}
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
		if(id==0){int n=ttyread(d,size);if(n!=-1)return n;if(f->flags&NONBLOCK)return -11;int rc=retry();if(cur->state==BLOCK&&serial_available)cur->wakeio=2;return rc;}
        int c = input(id);
		if (c < 0) {
			if (id == 4 && !serial_available)
				return -1;
            if(f->flags&NONBLOCK)return -11;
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
		if (wr && cur->uid)return -1;
        if (wr && n->aux == 21 && !n->pid) {
#ifdef MINIXEL_PANIC_TEST
            if (size == 5 && !memcmp(d, "panic", 5))
                panic("Manual kernel panic requested");
#endif
if(size==4&&d[0]=='h'&&d[1]=='a'&&d[2]=='l'&&d[3]=='t'){for(;;)asm volatile("cli;hlt");}if(size==6&&!memcmp(d,"reboot",6)){for(int i=0;i<100000;i++)if(!(in(0x64)&2)){out(0x64,0xfe);break;}}return -1;}
		if (wr) {
			if (n->aux == 14 && n->pid == 0)
				return control(d, size);
			if (n->aux == 15 && n->pid == 0) {
				int z = size;
				while (z > 0 && (d[z-1] == '\n' || d[z-1] == '\r'))
					z--;
				if (z == 6 && !memcmp(d, "commit", 6))
					return commit() == 0 ? size : -1;
				return -1;
			}
			return -1;
		}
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
		if (m>=0) f->pos += m;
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
		uchar *p = filepage(n,j);
		if (!p) {
			p = (void *)page();
			if (!p)
				break;
			contents(f->node, j * PAGE, p, PAGE);
			if (putpage(n,j,p)<0) { release(p); break; }
		}
		memcpy(p + k, d + done, m);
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
			bytes = (uint)nodes[i].size > ~0u-bytes ? ~0u : bytes + (uint)nodes[i].size;
			blocks += countpages(nodes+i);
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


static int seekfile(struct file *f, int off, uint whence)
{
    struct inode *n=nodes+f->node;
    if(n->type!=REG) return -1;
    int base;
    switch(whence) {case 0:base=0;break;case 1:base=f->pos;break;case 2:base=n->size;break;default:return -1;}
    if(off<0 ? 0u-(uint)off>(uint)base : (uint)off>PAGES*PAGE-(uint)base) return -1;
    f->pos=base+off;
    return f->pos;
}

/* Extended VFS ABI. Legacy STAT and READDIR keep their existing layout. */
static int fdmetadata(int op, uint fd, uint dst)
{
    if (fd >= NF || cur->fd[fd] < 0) return -9;
    struct file *f = files + cur->fd[fd];
    struct inode *n = nodes + f->node;
    if (op == FSTAT || op == FSTATX) {
        if(op==FSTATX && !valid(dst,sizeof(struct mxstatx),1))return -14;
        if (!valid(dst, sizeof(struct stat), 1)) return -1;
        *(struct stat *)dst = (struct stat){ n->type, n->mode,
            n->type == INFO && f->snap ? f->size : n->size, n->links, f->node };
        if(op==FSTATX){struct mxstatx *x=(void*)dst;x->uid=n->uid;x->gid=n->gid;}
        return 0;
    }
    if (n->type != DIR) return -20;
    if((f->flags&3)==WR)return -9;
    if (op == DIRREWIND) { f->pos = 0; return 0; }
    if (op != READDIRX || !valid(dst, sizeof(struct direntx), 1)) return -1;
    while (f->pos < ND) {
        struct dent *e = names + f->pos++;
        if (e->ino && e->dir == f->node) {
            struct direntx *out = (void *)dst;
            memset(out, 0, sizeof(*out));
            out->ino = e->ino;
            out->type = nodes[e->ino].type;
            copy(out->name, e->name, sizeof(out->name));
            return 1;
        }
    }
    return 0;
}

/* Never move a kernel namespace or its descendants. */
static int reserved_tree(int dir)
{
    int dev = lookup("/dev"), kern = lookup("/kern");
    for (int depth = 0; depth < ND; depth++) {
        if (dir == dev || dir == kern || dir == procroot) return 1;
        if (dir == 1) return 0;
        if (dir < 1 || dir >= NN) return 1;
        dir = parent(dir);
    }
    return 1;
}

/* All checks precede mutation. Moving a dent requires no allocation;
 * open descriptors remain bound to their original inode. */
static int moveentryat(int base,int base2,const char *from,const char *to)
{
    char a[32], b[32];
    int src = walkat(base,from,1,a), dst = walkat(base2,to,1,b);
    if(src<1)return src;if(dst<1)return dst;
    if(reserved_tree(src)||reserved_tree(dst))return -13;
    if (!permitted(nodes+src,3) || !permitted(nodes+dst,3)) return -13;
    int old = entry(src, a), new = entry(dst, b);
    if (old < 0) return -2;
    int ino = names[old].ino;
    if(!mayremove(src,ino))return -13;
    struct inode *n = nodes + ino;
    if (n->type != REG && n->type != DIR && n->type != LNK) return -1;
    if (n->type == DIR) {
        /* Keep root-level namespace anchors (especially /home) stable. */
        if (src == 1 || dst == 1) return -1;
        int d = dst, depth;
        for (depth = 0; depth < ND && d != 1; depth++) {
            if (d == ino || d < 1 || d >= NN) return -1;
            d = parent(d);
        }
        if (d != 1) return -1;
    }
    if (new >= 0) {
        int victim = names[new].ino;
        if(!mayremove(dst,victim))return -13;
        if (victim == ino) return 0;
        struct inode *v = nodes + victim;
        if ((v->type==DIR)!=(n->type==DIR) || (v->type!=REG&&v->type!=DIR&&v->type!=LNK)) return -1;
        if (v->type == DIR) {
            if (v->refs) return -1;
            for (int j = 0; j < ND; j++)
                if (names[j].ino && names[j].dir == victim) return -1;
        }
    }
    if (new >= 0) detach(new);
    names[old].dir = dst;
    copy(names[old].name, b, sizeof(names[old].name));
    return 0;
}

/* Advisory locks belong to the open description, not the fd or PID.
 * A shared/exclusive conversion relinquishes the previous lock before
 * waiting, as on BSD. No global lock table or extra inode references. */
static int lockfile(int fd, uint flags)
{
    if (fd<0 || fd>=NF || cur->fd[fd]<0 || (flags&~15u)) return -22;
    int mode=flags&~4u;
    if (mode!=1 && mode!=2 && mode!=8) return -22;
    struct file *f=files+cur->fd[fd];
    if (nodes[f->node].type!=REG) return -22;
    if (mode==8) { f->lock=0; wakeio(); return 0; }
    if (f->lock==mode) return 0;
    if (f->lock) { f->lock=0; wakeio(); }
    for (int i=0;i<NOPEN;i++) {
        struct file *q=files+i;
        if (q!=f && q->refs && q->node==f->node && q->lock && (mode==2 || q->lock==2))
            return (flags&4u)?-11:retry();
    }
    f->lock=mode;
    return 0;
}

/* Called with interrupts disabled; no user pointer or file reference survives retry. */
static int pollevents(int fd,int events)
{
    if (fd<0) return 0;
    if (fd>=NF || cur->fd[fd]<0) return MPOLLNVAL;
    struct file *f=files+cur->fd[fd];
    struct inode *n=nodes+f->node;
    int rd=(f->flags&3)!=WR, wr=(f->flags&3)!=RD, out=0;
    if (n->type==FIFO) {
        int peer=0;
        for (int j=0;j<NOPEN;j++) if (files[j].refs&&files[j].node==f->node&&(files[j].flags&3)==(wr?RD:WR)) {peer=1;break;}
        if (rd) {
            if (!peer) out|=MPOLLHUP;
            if (n->size && (events&MPOLLIN)) out|=MPOLLIN;
        } else {
            if (!peer) out|=MPOLLERR;
            else if ((uint)n->size<PAGE && (events&MPOLLOUT)) out|=MPOLLOUT;
        }
        return out;
    }
    if(n->type==PTY)return ptyevents(f,events);
    /* Type 6 is reserved (retired network nodes); reject unknown types. */
    if (n->type==NET) return MPOLLERR;
    if (n->type==DEV && n->aux==4 && !serial_available) return MPOLLERR;
    if (rd && (events&MPOLLIN)) {
        if (n->type!=DEV || (n->aux!=0&&n->aux!=3&&n->aux!=4&&n->aux!=7) || (n->aux==0?ttyready():inputready(n->aux))) out|=MPOLLIN;
    }
    if (wr && (events&MPOLLOUT) && n->type!=DIR) out|=MPOLLOUT;
    return out;
}
static int pollfiles(uint addr,uint count,int timeout)
{
    if (count>NF || timeout<-1 || !valid(addr,count*sizeof(struct mxpollfd),1)) {cur->poll_active=0;return -22;}
    struct mxpollfd *p=(void*)addr;
    int ready=0;
    for (uint i=0;i<count;i++) {p[i].revents=pollevents(p[i].fd,p[i].events);if(p[i].revents)ready++;}
    if (ready || !timeout) {cur->poll_active=0;return ready;}
    if (!cur->poll_active) {
        cur->poll_active=1;cur->poll_timed=timeout>=0;
        cur->poll_until=ticks+((uint)timeout+9)/10;
    }
    if (cur->poll_timed && (int)(ticks-cur->poll_until)>=0) {cur->poll_active=0;return 0;}
    int rc=retry();if(rc==-4){cur->poll_active=0;return rc;}cur->wakeio=4;return rc;
}
static int filectl(uint fd,uint cmd,uint value)
{
    if(fd>=NF||cur->fd[fd]<0)return -9;
    struct file *f=files+cur->fd[fd];
    switch(cmd){
    case 1:return !!(cur->cloexec&(1u<<fd));
    case 2:if(value&~1u)return -22;cur->cloexec=(cur->cloexec&~(1u<<fd))|(value<<fd);return 0;
    case 3:return f->flags&(3|APPEND|NONBLOCK);
    case 4:if(value&~(3u|APPEND|NONBLOCK))return -22;f->flags=(f->flags&~(APPEND|NONBLOCK))|(value&(APPEND|NONBLOCK));wakeio();return 0;
    case 0:case 5:{if(value>=NF)return -22;int n=fdslot(value);if(n<0)return -24;cur->fd[n]=cur->fd[fd];f->refs++;cur->cloexec&=~(1u<<n);if(cmd==5)cur->cloexec|=1u<<n;return n;}
    default:return -22;
    }
}
static int fsopat(int op,uint a,uint b,uint c,int base,int base2,uint flags);
static int dirbase(int fd,uint path)
{
    if(!valid(path,1,0))return -14;
    if(*(char*)path=='/')return 1;
    if(fd==MX_AT_FDCWD)return cur->cwd;
    if(fd<0||fd>=NF||cur->fd[fd]<0)return -9;
    int n=files[cur->fd[fd]].node;
    return nodes[n].type==DIR?n:-20;
}
static int atoperation(uint ptr)
{
    if(!valid(ptr,sizeof(struct mxat),0))return -22;
    struct mxat a=*(struct mxat*)ptr;
    uint allowed=0;int second=0;
    switch(a.op){
    case STATX:case CHOWN:case CHMOD:allowed=MX_AT_NOFOLLOW;break;
    case ACCESSX:allowed=MX_AT_NOFOLLOW|MX_AT_EACCESS;break;
    case OPENMODE:allowed=MX_AT_NOFOLLOW|MX_AT_DIRECTORY;break;
    case LINK:allowed=MX_AT_FOLLOW;second=1;break;
    case RENAME:second=1;break;
    case MKDIRMODE:case UNLINK:case RMDIR:case SYMLINK:case READLINK:case LSTATX:case CHDIR:break;
    default:return -22;
    }
    if(a.flags&~allowed)return -22;
    int base=dirbase(a.dirfd,a.path),base2=second?dirbase(a.dirfd2,a.b):base;
    if(base<1)return base;if(base2<1)return base2;
    return fsopat(a.op,a.path,a.b,a.c,base,base2,a.flags);
}
int fsop(int op,uint a,uint b,uint c)
{return op==ATOP?atoperation(a):fsopat(op,a,b,c,cur->cwd,cur->cwd,0);}
static int fsopat(int op, uint a, uint b, uint c,int base,int base2,uint flags)
{
    if(op==PTYOPEN)return ptyopen(a,b,c);
    if(op==TTYNAME)return ttynameop(a,b,c);
    if(op==PTYWIN){
        if(c>=3&&c<=4&&a<NF&&cur->fd[a]>=0&&files[cur->fd[a]].node==cons){
            if(c==3)return 0;
            if(b>2)return -22;
            if(b!=1){ttyclear();for(int j=0;j<TQ&&input(0)>=0;j++);}
            wakeio();return 0;
        }
        return ptyctl(op,a,b,c);
    }
    if(op>=TTYGET&&op<=TTYSETPGRP){
        if(a<NF&&cur->fd[a]>=0&&nodes[files[cur->fd[a]].node].type==PTY)return ptyctl(op,a,b,c);
        return ttyop(op,a,b,c);
    }
    if (op == POLL) return pollfiles(a,b,(int)c);
    if (op == FCTL) return filectl(a,b,c);
    if(op==FTRUNCATE || op==FCHMOD){
        if(a>=NF || cur->fd[a]<0)return -9;
        struct file *f=files+cur->fd[a];struct inode *n=nodes+f->node;
        if(op==FTRUNCATE){if((f->flags&3)==RD)return -9;return resizefile(n,b);}
        if(b>(n->type==DIR?01777u:0777u))return -22;
        if((n->type!=REG&&n->type!=DIR)||(cur->uid&&cur->uid!=n->uid)||(n->type==DIR&&reserved_tree(f->node)))return -13;
        n->mode=b;return 0;
    }
	if (op == FLOCK) return lockfile((int)a,b);
	if (op == GETFL) { if(a>=NF || cur->fd[a]<0)return -1; return files[cur->fd[a]].flags & (3|APPEND); }
	if (op == FSTAT || op == FSTATX || op == READDIRX || op == DIRREWIND) return fdmetadata(op,a,b);
	if (op == RENAME) {
		char from[PATH], to[PATH];
		if (ustr(a,from,PATH)<0 || ustr(b,to,PATH)<0) return -1;
		return moveentryat(base,base2,from,to);
	}
	char path[PATH], last[32], other[PATH];
	int d=0, i, e;
	if(op==READY){if(a>=NF||cur->fd[a]<0)return -1;struct file*f=files+cur->fd[a];struct inode*n=nodes+f->node;
 if((b!=RD&&b!=WR)||(b==RD&&(f->flags&3)==WR)||(b==WR&&(f->flags&3)==RD))return -1;
 if(n->type==FIFO){
  int peer=0;for(int j=0;j<NOPEN;j++)if(files[j].refs&&files[j].node==f->node&&(files[j].flags&3)==(b==WR?RD:WR)){peer=1;break;}
  return b==WR?(!peer||(uint)n->size<PAGE):(!peer||n->size>0);
 }
 if(n->type==PTY){int ev=ptyevents(f,b==RD?MPOLLIN:MPOLLOUT);return !!(ev&(MPOLLIN|MPOLLOUT|MPOLLHUP|MPOLLERR));}
 if(b==RD&&n->type==DEV&&(n->aux==0||n->aux==3||n->aux==4||n->aux==7))return n->aux==0?ttyready():inputready(n->aux);
 return 1;}
 if(op==ISATTY){
  if(a>=NF||cur->fd[a]<0)return 0;
  if(files[cur->fd[a]].node==cons)return 1;
  if(nodes[files[cur->fd[a]].node].type==PTY)return !files[cur->fd[a]].slot;
  if(files[cur->fd[a]].node<=0||nodes[files[cur->fd[a]].node].type!=FIFO)return 0;
  for(int j=0;j<NP;j++)if(procs[j].state&&procs[j].pid==cur->session&&procs[j].fd[0]==cur->fd[a])return 1;
  return 0;
 }
	if (op == LSEEK) {
		if(a>=NF||cur->fd[a]<0)return -1;
		return seekfile(files+cur->fd[a],(int)b,c);
	}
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
		if(l>b)return -34;
        if(!valid(a,l,1))return -14;
		memcpy((void *)a, rev + at, l);
		return 0;
	}
	if (op == READ || op == WRITE || op == CLOSE || op == DUP || op == READDIR) {
		if (a >= NF || cur->fd[a] < 0){if(op==READ)cur->tty_read_active=0;return -1;}
        struct file *f = &files[cur->fd[a]];
        if(op==READ&&(nodes[f->node].type!=PTY||!c||cur->tty_read_file!=cur->fd[a]))cur->tty_read_active=0;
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
		if (c > TOP-BASE || !valid(b, c, op == READ)){if(op==READ)cur->tty_read_active=0;return -1;}
		return transfer(f, op == WRITE, (char *)b, c);
	}
	if (ustr(a, path, PATH) < 0)
		return -1;
	if(op==SYMLINK){
        if(ustr(b,other,PATH)<0)return -22;
        d=walkat(base,path,1,last);if(d<1)return d;if(reserved_tree(d))return -13;
        return newlink(base,path,other);
    }
    if(op==READLINK){
        i=walkat(base,path,2,0);if(i<1)return i;
        if(nodes[i].type!=LNK)return -22;
        uint n=nodes[i].size;if(n>c)n=c;
        if(!c||!valid(b,n,1))return -22;
        memcpy((void*)b,nodes[i].pages[0],n);return n;
    }
    if(op==ACCESSX){
        if(b>7)return -22;
        uint uid=cur->uid,gid=cur->gid;
        if(!(flags&MX_AT_EACCESS)){cur->uid=cur->ruid;cur->gid=cur->rgid;}
        i=walkat(base,path,flags&MX_AT_NOFOLLOW?2:0,0);int ok=i>0 && permitted(nodes+i,b);
        cur->uid=uid;cur->gid=gid;
        return ok?0:i<1?i:-13;
    }
    int nofollow=op==UNLINK||op==RMDIR||op==LSTATX||(op==LINK&&!(flags&MX_AT_FOLLOW))||(flags&MX_AT_NOFOLLOW);
    i = walkat(base,path,nofollow?2:0,0);
	if (op == OPEN || op == OPENMODE) {
        int extended = op == OPENMODE;
        if (extended && (c & ~0777u)) return -22;
        if ((b & EXCL) && !(b & CREATE)) return -22;
        if ((b & EXCL) && walkat(base,path,2,0)>=1) return -17;
        if ((flags&MX_AT_DIRECTORY) && (b&CREATE)) return -22;
        if ((flags&MX_AT_DIRECTORY) && i>0 && nodes[i].type!=DIR && nodes[i].type!=LNK) return -20;
		if ((b & ~255u) || (b & 3) == 3 || ((b & (TRUNC | APPEND)) && !(b & 3)))
			return -22;
		int newfile=0;
		if (i == -2 && (b & CREATE)) {
			d = walkat(base,path,3,last);
			if(d<1)return d;
            if(reserved_tree(d)||!permitted(nodes+d,3))return -13;
			i = create(d, last, REG, extended ? (c & ~cur->umask) : 0644, 0, 0);if(i<0)return -28;newfile=i>0;
            if(newfile){nodes[i].uid=cur->uid;nodes[i].gid=cur->gid;}
		}
		if (i < 1)
			return i;
		struct inode *n = nodes + i;
        if(n->type==LNK)return -40;
        if((flags&MX_AT_DIRECTORY)&&n->type!=DIR)return -20;
		if (!newfile && (b & 3) != WR && !permitted(n,4) && !(n->type==INFO && n->pid))
			return -13;
		if ((b & 3) != RD && n->type == DIR)return -21;
        if ((b & 3) != RD && !newfile && !permitted(n,2))return -13;
		int fd = opened(i, b & (31|NONBLOCK|CLOEXEC));if(fd<0&&newfile)detach(entry(d,last));
		if (fd >= 0 && (b & TRUNC) && n->type == REG)
			clear(i);
		return fd;
	}
	if (op == MKDIR || op == MKDIRMODE) {
        if (op == MKDIRMODE && (b & ~01777u)) return -22;
		d = walkat(base,path,1,last);
		if(d<1)return d;
        if(reserved_tree(d)||!permitted(nodes+d,3))return -13;
        if(entry(d,last)>=0)return -17;
        i=create(d,last,DIR,op==MKDIRMODE?(b&~cur->umask):0755,0,0);
        if(i<1)return -28;nodes[i].uid=cur->uid;nodes[i].gid=cur->gid;return 0;
	}
	if (i < 1)
		return i;
	struct inode *n = nodes + i;
	if (op == CHDIR) {
		if(n->type!=DIR)return -20;
        if(!permitted(n,1))return -13;
		int old = cur->cwd;
		n->refs++;
		cur->cwd = i;
		nodes[old].refs--;
		collect(old);
		return 0;
	}
    if (op == CHOWN) {
        if(cur->uid || (n->type!=REG && n->type!=DIR && n->type!=LNK) || (n->type==DIR && reserved_tree(i)))return -13;
        if((b!=~0u && b>2147483647u)||(c!=~0u && c>2147483647u))return -22;
        if(b!=~0u)n->uid=b;if(c!=~0u)n->gid=c;return 0;
    }
    if (op == STAT || op == STATX || op==LSTATX) {
        if(op!=STAT && !valid(b,sizeof(struct mxstatx),1))return -1;
		if (!valid(b, sizeof(struct stat), 1))
			return -1;
		*(struct stat *)b = (struct stat) { n->type, n->mode, n->size, n->links, i };
        if(op!=STAT){struct mxstatx*x=(void*)b;x->uid=n->uid;x->gid=n->gid;}
		return 0;
	}
	if (op == CHMOD) {
        if(n->type==LNK)return -38;
		if ((n->type != REG && n->type != DIR) || b > (n->type==DIR?01777u:0777u) || (cur->uid && cur->uid!=n->uid) || (n->type==DIR && reserved_tree(i)))
			return -1;
		n->mode = b;
		return 0;
	}

	if (op == LINK) {
		if(n->type!=REG&&n->type!=LNK)return -13;
        if(ustr(b,other,PATH)<0)return -14;
        d=walkat(base2,other,1,last);if(d<1)return d;
        if(reserved_tree(d)||!permitted(nodes+d,3))return -13;
        if(entry(d,last)>=0)return -17;
        return attach(d,i,last)>0?0:-28;
	}
	if (op == UNLINK || op == RMDIR) {
		d = walkat(base,path,1,last);
        if(d<1 || reserved_tree(d) || (n->type==DIR&&reserved_tree(i)))return -13;
		if (d < 1 || !permitted(nodes+d,3) || (e = entry(d, last)) < 0 || names[e].ino != i)
			return -1;
		if(!mayremove(d,i))return -13;
		if (op == RMDIR) {
			if (n->type != DIR)return -20;
            if(n->refs)return -16;
			for (int j = 0; j < ND; j++)
				if (names[j].ino && names[j].dir == i)
					return -39;
		} else if (n->type == DIR)
			return -21;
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
				if (n->type != REG && n->type != DIR && n->type!=LNK)
					return -1;
				memset(&rec, 0, sizeof(rec));
				rec.dir = savedid[d->dir];
				copy(rec.name, d->name, 32);
				if (savedid[d->ino]) {
					rec.id = savedid[d->ino];
				} else {
					rec.id = savedid[d->ino] = next++;
					rec.type = n->type | ((n->uid || n->gid)?0x8000:0);
					rec.mode = n->mode;
					rec.size = n->size;
				}
				if (storageio(&rec, sizeof(rec)) < 0)
					return -1;
                if(rec.type&0x8000){uint ids[2]={n->uid,n->gid};if(storageio(ids,sizeof(ids))<0)return -1;}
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
		    || nodes[savedid[rec.dir]].type != DIR || rec.mode > ((rec.type&0x7fff)==DIR?01777:0777) || rec.name[31]
		    || !*rec.name)
			break;
		int slash = 0;
		for (char *s = rec.name; *s; s++)
			slash |= *s == '/';
		if (slash)
			break;
		uint ids[2]={0,0};
        if(rec.type&0x8000){rec.type&=0x7fff;if(!rec.type||storageio(ids,sizeof(ids))<0||ids[0]>2147483647u||ids[1]>2147483647u)break;}
        int d = savedid[rec.dir], i;
		if (!rec.type) {
			if (rec.id >= next || (nodes[savedid[rec.id]].type != REG && nodes[savedid[rec.id]].type!=LNK) || rec.size
			    || attach(d, savedid[rec.id], rec.name) < 0)
				break;
			i = savedid[rec.id];
		} else {
			if (rec.id != next || rec.size > PAGES * PAGE
			    || (rec.type != REG && rec.type != DIR && rec.type!=LNK) || (rec.type==LNK&&(!rec.size||rec.size>=PATH)) || (rec.type == DIR
									&& rec.size))
				break;
			i = create(d, rec.name, rec.type, rec.mode, 0, 0);
			if (i < 0)
				break;
			nodes[i].uid=ids[0];nodes[i].gid=ids[1];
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
			if (putpage(nodes+i,off/PAGE,p)<0) { release(p); goto bad; }
			if (storageio(p, m) < 0)
				goto bad;
            if(rec.type==LNK){for(uint j=0;j<m;j++)if(!p[j])goto bad;}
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
