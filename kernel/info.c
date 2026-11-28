#include "k.h"
const char *sysnames[NSYS]={"","read","write","open","close","fork","exec","wait","exit","getpid","pipe","dup","chdir","getcwd","stat","mkdir","unlink","link","readdir","sleep","kill","chmod","rmdir"};
void word(struct buf*b,const char*s){while(*s&&b->n<b->cap)b->p[b->n++]=*s++;}
void num(struct buf*b,uint v){char s[12];int n=0;do{s[n++]='0'+v%10;v/=10;}while(v);while(n&&b->n<b->cap)b->p[b->n++]=s[--n];}
void field(struct buf*b,const char*s,uint v){word(b,s);word(b," ");num(b,v);word(b,"\n");}
struct record {uint seq,tick,pid,type,a,b,c,d;};
static struct record ring[40];static uint seq,count,lost,target;
static const char *events[]={"syscall_enter","syscall_exit","fork","exec","exit","context_switch","page_fault","irq"};
void event(int type,uint a,uint b,uint c,uint d){if(!target||!cur||(target!=(uint)cur->pid&&target!=0xffffffff))return;ring[seq%40]=(struct record){seq+1,ticks,cur->pid,type,a,b,c,d};seq++;if(count==40)lost++;else count++;}
int control(const char*s,int n){uint t;if(n==4&&s[0]=='s'&&s[1]=='e'&&s[2]=='l'&&s[3]=='f')t=cur->pid;else if(n==3&&s[0]=='a'&&s[1]=='l'&&s[2]=='l')t=~0u;else if(n==3&&s[0]=='o'&&s[1]=='f'&&s[2]=='f'){target=0;return n;}else return -1;target=t;seq=count=lost=0;return n;}
int info(int id,int pid,char*s,int cap){struct buf buf={s,0,cap},*b=&buf;
 if(pid){struct proc*p=0;for(int i=0;i<NP;i++)if(procs[i].state&&procs[i].pid==pid)p=procs+i;if(!p)return 0;
 if(id==0||id==1){field(b,"pid",pid);field(b,"ppid",p->parent);word(b,"name ");word(b,p->name);word(b,"\nstate ");word(b,p->state==RUN?"runnable":p->state==BLOCK?"blocked":"zombie");word(b,"\n");field(b,"cpu_ticks",p->ticks);field(b,"switches",p->switches);uint pages=0;if(p->pt)for(int i=0;i<1024;i++)pages+=!!p->pt[i];field(b,"mapped_bytes",pages*PAGE);}
 if(id==2&&p->pt){for(int i=0;i<1024;){uint flags=p->pt[i]&7;if(!flags){i++;continue;}num(b,BASE+i*PAGE);word(b," ");while(i<1024&&(p->pt[i]&7)==flags)i++;num(b,BASE+i*PAGE);word(b,flags&2?" rw user\n":" r user\n");}}
 if(id==3)fdinfo(b,p);if(id==4){word(b,p->args);word(b,"\n");}return b->n;}
 switch(id){
 case 0:word(b,"MINIXEL 0.1\n");break;case 1:word(b,"i686\n");break;case 2:word(b,"minixel\n");break;
 case 3:word(b,"loader el-torito-bios\nroot embedded-ramfs\n");field(b,"e820_entries",*(volatile ushort*)0x4ffc);break;
 case 4:word(b,"vendor ");word(b,cpu);word(b,"\n");field(b,"signature",signature);break;
 case 5:field(b,"ticks",ticks);field(b,"hz",100);field(b,"seconds",ticks/100);break;
 case 6:field(b,"total",memtotal);field(b,"reserved",memtotal-usable*PAGE);field(b,"usable",usable*PAGE);field(b,"allocated",used*PAGE);field(b,"free",(usable-used)*PAGE);field(b,"page_size",PAGE);break;
 case 7:field(b,"usable",usable);field(b,"allocated",used);field(b,"free",usable-used);break;
 case 8:field(b,"switches",switches);field(b,"ticks",ticks);break;
 case 9:for(int i=0;i<16;i++){word(b,"irq");num(b,i);field(b,"",irqs[i]);}break;
 case 10:for(int i=1;i<NSYS;i++)field(b,sysnames[i],calls[i]);break;
 case 11:word(b,"cons vga-serial\nkbd i8042\nserial com1\nnull discard\nzero fill\n");break;
 case 12:fsstats(b);break;
 case 13:field(b,"lost",lost);for(uint i=0;i<count;i++){struct record*r=&ring[(seq-count+i)%40];num(b,r->seq);word(b," ");num(b,r->tick);word(b," ");num(b,r->pid);word(b," ");word(b,events[r->type]);word(b," ");if(r->type<=TRETURN&&r->a<NSYS)word(b,sysnames[r->a]);else num(b,r->a);word(b," ");if(r->type==TRETURN&&(int)r->b<0){word(b,"-");num(b,0-r->b);}else num(b,r->b);word(b," ");num(b,r->c);word(b," ");num(b,r->d);word(b,"\n");}break;
 case 14:field(b,"target",target);break;
 }return b->n;}
