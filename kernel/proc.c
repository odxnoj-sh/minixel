#include "k.h"
struct proc procs[NP], *cur;
uint ticks, irqs[16], calls[NSYS], switches, uptime_seconds;
static uint second_ticks;
static int nextpid = 1;
static char args[2][MAXARG][MAXSTR];
static int argc[2];
struct elf {
	uchar ident[16];
	ushort type, machine;
	uint ver, entry, ph, sh, flags;
	ushort eh, pe, pn, se, sn, si;
};
struct phdr {
	uint type, off, va, pa, filesz, memsz, flags, align;
};
static char *phys(struct proc *p, uint va)
{
	return (char *)(p->pt[(va - BASE) / PAGE] & ~4095u) + (va % PAGE);
}

static int vector(uint v, int which)
{
	argc[which] = 0;
	if (!v)
		return 0;
	for (int i = 0; i <= MAXARG; i++) {
		if (!valid(v, 4, 0))
			return -1;
		uint s = *(uint *)v;
		v += 4;
		if (!s)
			return 0;
		if (i == MAXARG || ustr(s, args[which][i], MAXSTR) < 0)
			return -1;
		argc[which]++;
	}
	return -1;
}

static int load(struct proc *p, const char *path)
{
	int chars = 0;
	for (int i = 0; i < argc[0]; i++)
		chars += len(args[0][i]) + 1;
	if (chars > (int)sizeof(p->args))
		return -1;
	int id = lookup(path);
	struct elf h;
	struct phdr ph;
	if (!executable(id) || contents(id, 0, &h, sizeof(h)) != sizeof(h)
	    || *(uint *)h.ident != 0x464c457f || h.ident[4] != 1 || h.ident[5] != 1
	    || h.ident[6] != 1 || h.machine != 3 || h.type != 2 || h.ver != 1 || h.eh != sizeof(h)
	    || h.pe != sizeof(ph) || h.pn > 16 || h.ph > 0x100000)
		return -1;
	static struct proc temp;
	struct proc *t = &temp;
	if (space(t) < 0)
		return -1;
	int entry = 0;
	for (int i = 0; i < h.pn; i++) {
		if (contents(id, h.ph + i * sizeof(ph), &ph, sizeof(ph)) != sizeof(ph))
			goto bad;
		if (ph.type == 2 || ph.type == 3)
			goto bad;
		if (ph.type != 1)
			continue;
		if (ph.filesz > ph.memsz
		    || (ph.align > 1
			&& ((ph.align & (ph.align - 1)) || ((ph.va - ph.off) & (ph.align - 1)))))
			goto bad;
		if (!ph.memsz)
			continue;
		if (ph.va < BASE || ph.va >= TOP - 17 * PAGE || ph.memsz > TOP - 17 * PAGE - ph.va
		    || ph.filesz > ph.memsz || ph.off > 0x100000 || (ph.flags & 3) == 3)
			goto bad;
		if (h.entry >= ph.va && h.entry - ph.va < ph.filesz && (ph.flags & 1))
			entry = 1;
		for (uint va = ph.va & ~4095u; va < ph.va + ph.memsz; va += PAGE)
			if (map(t, va, ph.flags & 2) < 0)
				goto bad;
		for (uint j = 0; j < ph.filesz;) {
			uint va = ph.va + j, m = PAGE - va % PAGE;
			if (m > ph.filesz - j)
				m = ph.filesz - j;
			if (contents(id, ph.off + j, phys(t, va), m) != (int)m)
				goto bad;
			j += m;
		}
	}
	if (!entry)
		goto bad;
	for (uint va = TOP - 16 * PAGE; va < TOP; va += PAGE)
		if (map(t, va, 1) < 0)
			goto bad;
	uint sp = TOP, ptr[2][MAXARG + 1], vec[2];
	for (int k = 0; k < 2; k++) {
		for (int i = 0; i < argc[k]; i++) {
			int n = len(args[k][i]) + 1;
			sp -= n;
			ptr[k][i] = sp;
			for (int j = 0; j < n; j++)
				*phys(t, sp + j) = args[k][i][j];
		} ptr[k][argc[k]] = 0;
	}
	sp &= ~3u;
	for (int k = 1; k >= 0; k--) {
		for (int i = argc[k]; i >= 0; i--) {
			sp -= 4;
			*(uint *)phys(t, sp) = ptr[k][i];
		} vec[k] = sp;
	}
	sp -= 4;
	*(uint *)phys(t, sp) = vec[1];
	sp -= 4;
	*(uint *)phys(t, sp) = vec[0];
	sp -= 4;
	*(uint *)phys(t, sp) = argc[0];
	activate(0);
	drop(p);
	p->brkbase=BASE;for(int j=0;j<1007;j++)if(t->pt[j])p->brkbase=BASE+(j+1)*PAGE;p->brkend=p->brkbase;
	p->pd = t->pd;
	p->pt = t->pt;
	t->pd = t->pt = 0;
	activate(p);
	const char *name = path;
	for (const char *s = path; *s; s++)
		if (*s == '/')
			name = s + 1;
	copy(p->name, name, 32);
	struct buf b = { p->args, 0, sizeof(p->args) - 1 };
	for (int i = 0; i < argc[0]; i++) {
		if (i)
			word(&b, " ");
		word(&b, args[0][i]);
	}
	p->args[b.n] = 0;
	*p->f = (struct frame) {.eip = h.entry,.esp = sp,.cs = 27,.ss = 35,.flags = 0x202,
	    .ds = 35, .es = 35, .fs = 35, .gs = 35 };
	fpreset(p);
	return 0;
      bad:drop(t);
	return -1;
}

static struct proc *slot(void)
{
	if (nextpid == 2147483647)
		return 0;
	for (int i = 0; i < NP; i++)
		if (!procs[i].state) {
			struct proc *p = procs + i;
			memset(p, 0, sizeof(*p));
			p->pid = nextpid++;
			if (procdir(p->pid) < 0)
				return 0;
			p->state = RUN;
			p->f = (struct frame *)(p->stack + 1536) - 1;
			return p;
		}
	return 0;
}

static int clone(void)
{
	if(cur->jobactive && cur->cancelled) return -1;
	struct proc *p = slot();
	if (!p)
		return -1;
	if (space(p) < 0)
		goto bad;
	for (int i = 0; i < 1024; i++)
		if (cur->pt[i]) {
			if (map(p, BASE + i * PAGE, cur->pt[i] & 2) < 0)
				goto bad;
			memcpy(phys(p, BASE + i * PAGE), phys(cur, BASE + i * PAGE), PAGE);
		}
	inherit(p, cur);
	p->brkbase=cur->brkbase;p->brkend=cur->brkend;
	p->parent = cur->pid;
	p->session = cur->session;
	fpsave(cur);
	memcpy(p->fp, cur->fp, sizeof(p->fp));
	*p->f = *cur->f;
	p->f->eax = 0;
	copy(p->name, cur->name, 32);
	copy(p->args, cur->args, sizeof(p->args));
	tracefork(p->pid);
	event(TFORK, p->pid, 0, 0, 0);
	return p->pid;
      bad:drop(p);
	unproc(p->pid);
	p->state = UNUSED;
	return -1;
}

void wakeio(void)
{
	for (int i = 0; i < NP; i++)
		if (procs[i].state == BLOCK && procs[i].wakeio)
			procs[i].state = RUN;
}

int retry(void)
{
	cur->retrying = 1;
	cur->state = BLOCK;
	cur->wakeio = 1;
	cur->f->eip -= 2;
	return cur->f->eax;
}

static void die(struct proc *p, int rc)
{
	if (p->pid == 1)
		panic("init exited");
	event(TEXIT, p->pid, rc, 0, 0);
	traceend(p->pid);
	p->state = ZOMBIE;
	p->status = rc;
	closeall(p);
	if (p == cur)
		activate(0);
	drop(p);
	for (int i = 0; i < NP; i++)
		if (procs[i].parent == p->pid)
			procs[i].parent = 1;
	wakeio();
}

/* Each interactive terminal has a session leader. A foreground command
 * and every descendant inherit the session, including orphaned children.
 * Cancel only the selected session, never init or another terminal. */
static int live(struct proc *p){return p->state==RUN||p->state==BLOCK;}
static int canceljob(struct proc *leader,int closing){
 if(!closing&&!leader->jobactive)return 0;
 int id=leader->pid,rc=closing?143:130;
 if(!closing)leader->cancelled=1;
 for(int i=0;i<NP;i++){
  struct proc *p=procs+i;
  if(p!=leader&&p!=cur&&live(p)&&p->session==id)die(p,rc);
 }
 if(cur!=leader&&live(cur)&&cur->session==id)die(cur,rc);
 if(closing&&live(leader))die(leader,rc);
 return 1;
}
static int jobctl(uint action,uint pid){
 if(action==JOB_REGISTER){
  if(pid>1||(pid==1&&cur->parent!=1))return -1;
  cur->session=cur->pid;cur->consolejob=pid==1;return 0;
 }
 if(action==JOB_BEGIN||action==JOB_END){
  if(cur->session!=cur->pid)return 0;
  if(action==JOB_BEGIN){cur->jobactive=1;cur->cancelled=0;return 0;}
  int rc=cur->cancelled;cur->jobactive=cur->cancelled=0;return rc;
 }
 if(action!=JOB_INTERRUPT&&action!=JOB_CLOSE)return -1;
 for(int i=0;i<NP;i++){
  struct proc *p=procs+i;
  if(p->state&&p->parent==cur->pid&&(uint)p->pid==pid)
   return canceljob(p,action==JOB_CLOSE);
 }
 return -1;
}
/* Run only at a user trap boundary or in the scheduler, never from
 * a nested IRQ while another kernel operation uses the address space. */
int consolejobactive(void){
 if(graphics)return 0;
 for(int i=0;i<NP;i++)if(live(procs+i)&&procs[i].consolejob&&procs[i].jobactive)return 1;
 return 0;
}
static void consolebreak(void){
 if(graphics)return;
 for(int i=0;i<NP;i++){
  struct proc *p=procs+i;
  if(live(p)&&p->consolejob&&p->jobactive){
   serialpoll();if(takebreak())canceljob(p,0);
   return;
  }
 }
}

static int waitchild(int pid, uint dest)
{
	if (dest && !valid(dest, 4, 1))
		return -1;
	int any = 0;
	for (int i = 0; i < NP; i++) {
		struct proc *p = procs + i;
		if (!p->state || p->parent != cur->pid || (pid != -1 && pid != p->pid))
			continue;
		any = 1;
		if (p->state == ZOMBIE) {
			if (dest)
				*(int *)dest = p->status;
			unproc(p->pid);
			p->state = UNUSED;
			return p->pid;
		}
	}
	return any ? retry() : -1;
}

void procinit(void)
{
	cur = slot();
	if (!cur)
		panic("init slot");
	rootfds(cur);
	argc[0] = 1;
	copy(args[0][0], "/bin/init", MAXSTR);
	if (load(cur, "/bin/init") < 0)
		panic("init ELF");
	kstack((uint)(cur->stack + 1536));
	enter(cur->f);
}

static int dispatch(int op, uint a, uint b, uint c)
{
	char path[PATH];
	switch (op) {
	case JOBCTL: return jobctl(a,b);
	case FORK:
		return clone();
	case EXEC:
		if (ustr(a, path, PATH) < 0 || vector(b, 0) < 0 || vector(c, 1) < 0)
			return -1;
		if (load(cur, path) < 0)
			return -1;
		event(TEXEC, 0, 0, 0, 0);
		return 0;
	case SBRK:return grow((int)a);
	case GETPID:
		return cur->pid;
	case EXIT:
		die(cur, a & 255);
		return 0;
	case WAIT:
		return waitchild(a, b);
	case SLEEP:
		if (a > 0x7fffffff || b > 1)
			return -1;
		cur->wake = ticks + a;
        /* Optional interruptible idle: wake on pipe/input IRQ or timeout. */
        cur->wakeio = b==1 ? 3 : 0;
        cur->state = a && !(b==1&&(inputready(3)||inputready(7))) ? BLOCK : RUN;
		return 0;
	case KILL:
		for (int i = 0; i < NP; i++)
			if (a > 1 && procs[i].state && procs[i].state != ZOMBIE
			    && (uint)procs[i].pid == a) {
				die(procs + i, 143);
				return 0;
			}
		return -1;
	case READ: case WRITE: case OPEN: case CLOSE: case PIPE: case DUP:
	case CHDIR: case GETCWD: case STAT: case MKDIR: case UNLINK: case LINK:
	case READDIR: case CHMOD: case RMDIR: case RENAME: case ISATTY: case READY:
		return fsop(op, a, b, c);
	default:
		return -1;
	}
}

extern void keyirq(void);
struct frame *trap(struct frame *f)
{
	uint v = f->vector;
	if (v >= 32 && v < 48) {
		irqs[v - 32]++;
		event(TIRQ, v - 32, 0, 0, 0);
		if (v == 32) {
			ticks++;
            serialpoll();
			if (++second_ticks == 100) {
				second_ticks = 0;
				uptime_seconds++;
			}
            /* Recover pending controller bytes even if an IRQ edge was lost. */
            if(in(0x64)&1){keyirq();wakeio();}
			if ((f->cs & 3) == 3 && cur)
				cur->ticks++;
			for (int i = 0; i < NP; i++)
				if (procs[i].state == BLOCK
				    && ((procs[i].wakeio==2 && inputready(0)) || ((procs[i].wakeio==0||procs[i].wakeio==3) && (int)(ticks - procs[i].wake) >= 0)))
					procs[i].state = RUN;
		}
		if (v == 33 || v==44) {
			keyirq();
			wakeio();
		}
		if (v >= 40)
			out(0xa0, 32);
		out(0x20, 32);
		if ((f->cs & 3) == 0)
			return f;
	}
	/* A supervisor exception must never replace the saved user frame. */
	if ((f->cs & 3) != 3)
		panictrap(f);
	if (!cur || cur->state != RUN)
		panic("trap without runnable process");
	cur->f = f;
	if(v>=32&&v<48)consolebreak();
	if (v == 128) {
		uint op = f->eax;
		if (op && op < NSYS) {
			if (!cur->retrying) {
				calls[op]++;
				event(TENTER, op, f->ebx, f->ecx, f->edx);
			}
			cur->retrying = 0;
			uint ip = f->eip;
			int rc = dispatch(op, f->ebx, f->ecx, f->edx);
			f->eax = rc;
			if (cur->state != ZOMBIE && op != EXIT && !(op == EXEC && !rc)
			    && !(cur->state == BLOCK && cur->wakeio && f->eip == ip - 2))
				event(TRETURN, op, rc, 0, 0);
		} else
			f->eax = -1;
		if (cur->state == RUN)
			return f;
	} else if (v < 32 || v >= 48) {
		uint addr = 0;
		if (v == 14) {
			asm volatile ("mov %%cr2,%0":"=r" (addr));
			event(TFAULT, addr, f->error, f->eip, 0);
		}
		die(cur, 128 + v);
	}
	schedules++;int start = cur - procs;
	for (;;) {
        consolebreak();
		for (int j = 1; j <= NP; j++) {
			struct proc *p = procs + ((start + j) % NP);
			if (p->state == RUN) {
				if (p != cur) {
					event(TSWITCH, p->pid, 0, 0, 0);
					p->switches++;
					switches++;
					if (cur->state != ZOMBIE)
						fpsave(cur);
					fprestore(p);
				}
				cur = p;
				activate(p);
				kstack((uint)(p->stack + 1536));
				return p->f;
			}
		}
		asm volatile ("sti; hlt; cli":::"memory");
	}
}
