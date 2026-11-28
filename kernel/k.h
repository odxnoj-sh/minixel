#include "abi.h"
#define PAGE 4096u
#define BASE 0x40000000u
#define TOP (BASE+0x400000u)
#define NP 24
#define NF 24
#define NOPEN 128
#define MAXARG 96
#define MAXSTR 128
#define PATH 192
struct frame {
	uint edi, esi, ebp, sp, ebx, edx, ecx, eax, vector, error, eip, cs, flags, esp, ss;
};
enum { UNUSED, RUN, BLOCK, ZOMBIE };
struct proc {
	int pid, parent, state, status, cwd, fd[NF], wakeio, retrying;
	uint brkbase, brkend;
	uint ticks, switches, wake, *pd, *pt;
	struct frame *f;
	char name[32], args[1536];
	uint stack[1536];
};
extern struct proc procs[NP], *cur;
extern uint ticks, irqs[16], calls[NSYS], switches, memtotal, usable, used, limit;
extern char cpu[16];
extern uint signature;
static inline void out(ushort p, uchar v)
{
	asm volatile ("outb %0,%1"::"a" (v), "Nd"(p));
}

static inline uchar in(ushort p)
{
	uchar v;
	asm volatile ("inb %1,%0":"=a" (v):"Nd"(p));
	return v;
}

void *memset(void *, int, uint);
void *memcpy(void *, const void *, uint);
int len(const char *);
int eq(const char *, const char *);
void copy(char *, const char *, int);
void panic(const char *);
void console(int, int);
int input(int);
void hw(void);
void kstack(uint);
uint *page(void);
void release(void *);
void memory(void);
void activate(struct proc *);
int space(struct proc *);
void drop(struct proc *);
int map(struct proc *, uint, int);
int valid(uint, uint, int);
int ustr(uint, char *, int);
void fsinit(void);
void inherit(struct proc *, struct proc *);
void closeall(struct proc *);
int fsop(int, uint, uint, uint);
int lookup(const char *);
int contents(int, uint, void *, uint);
int executable(int);
void procinit(void);
struct frame *trap(struct frame *);
void enter(struct frame *) __attribute__((noreturn));
void wakeio(void);
int retry(void);
void event(int, uint, uint, uint, uint);
int info(int, int, char *, int);
int control(const char *, int);
enum { TENTER, TRETURN, TFORK, TEXEC, TEXIT, TSWITCH, TFAULT, TIRQ };
extern const char *sysnames[NSYS];
struct buf {
	char *p;
	int n, cap;
};
void word(struct buf *, const char *);
void num(struct buf *, uint);
void field(struct buf *, const char *, uint);
void fsstats(struct buf *);
void fdinfo(struct buf *, struct proc *);
int procdir(int);
void unproc(int);
void rootfds(struct proc *);
extern const char *knames[], *pnames[];
void tracefork(int);
void traceend(int);
int storageinit(void);
int commit(void);
int storageio(void *, uint);
int snapshot(int);
void storageinfo(struct buf *);
extern int mounted;
#include "netabi.h"
extern int ethernet;
void netinit(void);void netpoll(void);int netopen(int);void netclose(int);
int netio(int,int,int,char*,uint,int*);void netinfo(struct buf*);
int netdir(int,int,int);void networkfiles(void);
extern uint schedules;int grow(int);
int memcmp(const void*,const void*,uint);void rtcinfo(struct buf*);
