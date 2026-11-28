#include "u.h"
#define CMD(n) static int __attribute__((unused)) u_##n(int ac __attribute__((unused)),char **av __attribute__((unused)))
static int copystr(char*d,int cap,const char*s){if(len(s)>=cap)return -1;while((*d++=*s++));return 0;}
static void nl(void){put(1,"\n");}
CMD(true){return 0;}CMD(false){return 1;}
CMD(echo){for(int i=1;i<ac;i++){if(i>1)put(1," ");if(put(1,av[i])<0)return 1;}return put(1,"\n")<0;}
CMD(cat){if(ac==1)return stream(0,1);int r=0;for(int i=1;i<ac;i++)r|=eq(av[i],"-")?stream(0,1):show(av[i]);return r;}
CMD(pwd){char p[192];if(S(GETCWD,p,sizeof(p),0)<0)return 1;put(1,p);nl();return 0;}
CMD(env){for(char**p=env;*p;p++){put(1,*p);nl();}return 0;}
CMD(mkdir){int r=ac==1;for(int i=1;i<ac;i++)r|=S(MKDIR,av[i],0,0)<0;return r;}
CMD(rmdir){int r=ac==1;for(int i=1;i<ac;i++)r|=S(RMDIR,av[i],0,0)<0;return r;}
CMD(rm){int r=ac==1;for(int i=1;i<ac;i++)r|=S(UNLINK,av[i],0,0)<0;return r;}
CMD(ln){return ac!=3||S(LINK,av[1],av[2],0)<0;}
CMD(mv){if(u_ln(ac,av))return 1;if(S(UNLINK,av[1],0,0)<0){S(UNLINK,av[2],0,0);return 1;}return 0;}
CMD(cp){struct stat a,b;if(ac!=3||stat(av[1],&a)<0||a.type!=REG||(stat(av[2],&b)==0&&a.ino==b.ino))return 1;int f=open(av[1],RD),g=open(av[2],WR|CREATE|TRUNC);if(f<0||g<0)return 1;return stream(f,g);}
CMD(touch){int r=ac==1;for(int i=1;i<ac;i++){int f=open(av[i],CREATE|WR);if(f<0)r=1;else close(f);}return r;}
CMD(chmod){if(ac!=3)return 1;uint m=0;for(char*s=av[1];*s;s++){if(*s<'0'||*s>'7'||m>077)return 1;m=m*8+*s-'0';}return S(CHMOD,av[2],m,0)<0;}
static void mode(struct stat*s){char m[11];m[0]=s->type==DIR?'d':s->type==DEV?'c':'-';for(int i=0;i<9;i++)m[i+1]=s->mode&(0400>>i)?"rwx"[i%3]:'-';m[10]=0;put(1,m);}
static int listitem(const char*path,const char*name,int l){if(l){struct stat s;if(stat(path,&s)<0)return 1;mode(&s);put(1," ");number(1,s.links);put(1," ");number(1,s.size);put(1," ");}put(1,name);nl();return 0;}
CMD(ls){int l=0,a=0,i=1;while(i<ac&&av[i][0]=='-'){for(char*s=av[i]+1;*s;s++){if(*s=='l')l=1;else if(*s=='a')a=1;else return 2;}i++;}
 do{const char*path=i<ac?av[i]:".";struct stat st;if(stat(path,&st)<0)return 1;if(st.type!=DIR){if(listitem(path,path,l))return 1;}else{int f=open(path,RD);if(f<0)return 1;struct dirent d;int r;char p[192];if(a){join(p,192,path,".");listitem(p,".",l);join(p,192,path,"..");listitem(p,"..",l);}while((r=readdir(f,&d))>0){if(!a&&d.name[0]=='.')continue;if(join(p,192,path,d.name)<0||listitem(p,d.name,l))return 1;}close(f);if(r<0)return 1;}}while(++i<ac);return 0;}
CMD(stat){struct stat s;if(ac!=2||stat(av[1],&s)<0)return 1;number(1,s.ino);put(1," ");return listitem(av[1],av[1],1);}
CMD(mem){return show("/kern/memory");}CMD(uptime){return show("/kern/uptime");}CMD(df){return show("/kern/memory");}
static int get(const char*path,char*b,int cap){int f=open(path,RD);if(f<0)return -1;int n=read(f,b,cap-1);close(f);if(n>=0){if(n&&b[n-1]=='\n')n--;b[n]=0;}return n;}
CMD(uname){if(ac==2&&eq(av[1],"-m"))return show("/kern/arch");if(ac==2&&eq(av[1],"-a")){char v[64],h[64],a[64];if(get("/kern/version",v,64)<0||get("/kern/hostname",h,64)<0||get("/kern/arch",a,64)<0)return 1;put(1,v);put(1," ");put(1,h);put(1," ");put(1,a);nl();return 0;}if(ac!=1)return 2;put(1,"MINIXEL\n");return 0;}
CMD(ps){int f=open("/proc",RD);if(f<0)return 1;put(1,"PID COMMAND\n");struct dirent d;while(readdir(f,&d)>0){char dir[64],p[96],s[512];join(dir,64,"/proc",d.name);join(p,96,dir,"cmdline");if(get(p,s,sizeof(s))>=0){put(1,d.name);put(1," ");put(1,s);nl();}}return 0;}
CMD(kill){return ac!=2||S(KILL,integer(av[1]),0,0)<0;}
CMD(sleep){int n=ac==2?integer(av[1]):-1;return n<0||n>21474836||S(SLEEP,n*100,0,0)<0;}
CMD(test){if(ac==2)return !*av[1];if(ac==3){struct stat s;if(eq(av[1],"-n"))return !*av[2];if(eq(av[1],"-z"))return !!*av[2];if(stat(av[2],&s)<0)return 1;if(eq(av[1],"-e"))return 0;if(eq(av[1],"-f"))return s.type!=REG;if(eq(av[1],"-d"))return s.type!=DIR;}if(ac==4&&eq(av[2],"="))return !eq(av[1],av[3]);return 2;}
CMD(wc){int i=1,opt=0;if(i<ac&&av[i][0]=='-'){if(eq(av[i],"-c"))opt='c';else if(eq(av[i],"-l"))opt='l';else return 2;i++;}int f=i<ac?open(av[i],RD):0;if(f<0||ac>i+1)return 1;uint chars=0,lines=0,words=0;int inword=0,n;char b[512];while((n=read(f,b,sizeof(b)))>0){chars+=n;for(int j=0;j<n;j++){lines+=b[j]=='\n';if(b[j]>' '){words+=!inword;inword=1;}else inword=0;}}if(!opt||opt=='l')number(1,lines);if(!opt){put(1," ");number(1,words);put(1," ");}if(!opt||opt=='c')number(1,chars);if(i<ac){put(1," ");put(1,av[i]);}nl();return n<0;}
struct reader {int f,at,n;char data[512];};
static int readline(struct reader*r,char*s,int cap){int n=0;for(;;){if(r->at==r->n){r->n=read(r->f,r->data,sizeof(r->data));r->at=0;if(r->n<0)return -1;if(!r->n)break;}char c=r->data[r->at++];if(n+1==cap)return -1;s[n++]=c;if(c=='\n')break;}s[n]=0;return n;}
static int contains(char*s,char*p){for(;;){int i=0;while(p[i]&&s[i]==p[i])i++;if(!p[i])return 1;if(!*s++)return 0;}}
CMD(grep){int i=1,numbered=i<ac&&eq(av[i],"-n");i+=numbered;if(i>=ac||ac>i+2)return 2;char *pat=av[i++];struct reader r={.f=i<ac?open(av[i],RD):0};char line[1024];int n,k=0,found=0;while((n=readline(&r,line,sizeof(line)))>0){k++;if(contains(line,pat)){if(numbered){number(1,k);put(1,":");}put(1,line);found=1;}}return n<0?2:!found;}
static int ends(int ac,char**av,int tail){int i=1,count=10;if(i<ac&&eq(av[i],"-n")){if(i+1>=ac)return 2;count=integer(av[i+1]);i+=2;}if(count<0||ac>i+1)return 2;
 struct reader r={.f=i<ac?open(av[i],RD):0};if(r.f<0)return 1;if(!count)return 0;char line[1024];static char ring[64][1024];if(tail&&count>64)return 2;int k=0,n=0;while((tail||k<count)&&(n=readline(&r,line,sizeof(line)))>0){if(tail)copystr(ring[k%count],1024,line);else put(1,line);k++;}if(tail)for(int j=k>count?k-count:0;j<k;j++)put(1,ring[j%count]);return n<0;}
CMD(head){return ends(ac,av,0);}CMD(tail){return ends(ac,av,1);}
CMD(sort){static char lines[128][256];int order[128];struct reader r={.f=ac>1?open(av[1],RD):0};int n=0,k;char s[256];while((k=readline(&r,s,256))>0){if(n==128)return 1;copystr(lines[n],256,s);int j=n;while(j&&cmp(lines[order[j-1]],s)>0){order[j]=order[j-1];j--;}order[j]=n++;}if(k<0)return 1;for(int i=0;i<n;i++)put(1,lines[order[i]]);return 0;}
CMD(uniq){struct reader r={.f=ac>1?open(av[1],RD):0};char prev[1024]={0},s[1024];int n;while((n=readline(&r,s,1024))>0)if(!eq(s,prev)){put(1,s);copystr(prev,1024,s);}return n<0;}
CMD(cut){char delim='\t';int field=0,i=1;while(i<ac&&av[i][0]=='-'){char op=av[i][1];char*s=av[i]+2;if(!*s){if(++i==ac)return 2;s=av[i];}if(op=='d'&&len(s)==1)delim=*s;else if(op=='f')field=integer(s);else return 2;i++;}if(field<1)return 2;struct reader r={.f=i<ac?open(av[i],RD):0};char line[1024];int n;while((n=readline(&r,line,1024))>0){int k=1,has=0;for(int j=0;j<n;j++)has|=line[j]==delim;for(int j=0;j<n;j++){if(line[j]==delim)k++;else if(line[j]=='\n'||k==field||!has)send(1,line+j,1);}}return n<0;}
CMD(tr){if(ac!=3||!len(av[2]))return 2;int n,m=len(av[2]);char b[512];while((n=read(0,b,512))>0){for(int i=0;i<n;i++)for(int j=0;av[1][j];j++)if(b[i]==av[1][j]){b[i]=av[2][j<m?j:m-1];break;}if(send(1,b,n)<0)return 1;}return n<0;}
CMD(tee){int f[19],n;for(int i=1;i<ac;i++)if((f[i-1]=open(av[i],WR|CREATE|TRUNC))<0)return 1;char b[512];while((n=read(0,b,512))>0){if(send(1,b,n)<0)return 1;for(int i=1;i<ac;i++)if(send(f[i-1],b,n)<0)return 1;}return n<0;}
static int tree(const char*p,int du,int depth,uint*total){struct stat s;if(depth>40||stat(p,&s)<0)return 1;uint sum=s.size;if(!du){put(1,p);nl();}if(s.type==DIR){int f=open(p,RD);if(f<0)return 1;struct dirent d;while(readdir(f,&d)>0){char child[192];uint v;if(join(child,192,p,d.name)<0||tree(child,du,depth+1,&v))return 1;sum+=v;}close(f);}if(du){number(1,sum);put(1," ");put(1,p);nl();}*total=sum;return 0;}
CMD(find){uint total;return tree(ac>1?av[1]:".",0,0,&total);}
CMD(du){uint total;return tree(ac>1?av[1]:".",1,0,&total);}
CMD(od){int f=ac>1?open(av[1],RD):0,n;uchar b[16];const char*h="0123456789abcdef";while((n=read(f,b,16))>0){for(int i=0;i<n;i++){char v[]={h[b[i]>>4],h[b[i]&15],' '};send(1,v,3);}nl();}return n<0;}
CMD(cmp){if(ac!=3)return 2;int x=open(av[1],RD),y=open(av[2],RD);if(x<0||y<0)return 2;char a,b;int n,m;do{n=read(x,&a,1);m=read(y,&b,1);if(n<0||m<0)return 2;if(n!=m||(n&&a!=b))return 1;}while(n);return 0;}
CMD(basename){if(ac!=2)return 1;char*p=av[1];for(char*s=p;*s;s++)if(*s=='/'&&s[1])p=s+1;put(1,p);nl();return 0;}
CMD(dirname){if(ac!=2)return 1;char*p=av[1],*end=0;for(char*s=p;*s;s++)if(*s=='/')end=s;if(!end)put(1,".");else send(1,p,end==p?1:end-p);nl();return 0;}
CMD(printf){if(ac<2)return 2;int i=2;for(char*s=av[1];*s;s++){if(*s=='%'&&s[1]=='s'){put(1,i<ac?av[i++]:"");s++;}else if(*s=='%'&&s[1]=='%'){put(1,"%");s++;}else if(*s=='\\'&&s[1]=='n'){nl();s++;}else send(1,s,1);}return 0;}
CMD(trace){if(ac<2)return 2;int p=fork();if(p<0)return 1;if(!p){int f=open("/kern/tracectl",WR);if(f<0||write(f,"self",4)!=4)exit(1);close(f);run(av+1,env);exit(127);}int s;if(wait(p,&s)<0)return 1;int f=open("/kern/tracectl",WR);if(f<0||write(f,"off",3)!=3)return 1;close(f);return show("/kern/trace")?1:s;}
static char*value(char*s,const char*key){while(*s){char*p=s;int i=0;while(key[i]&&key[i]==*p)p++,i++;if(!key[i]&&*p==' '){char*v=++p;while(*p&&*p!='\n')p++;*p=0;return v;}while(*s&&*s!='\n')s++;if(*s)s++;}return 0;}
CMD(fetch){int no=ac==2&&eq(av[1],"-n"),only=ac==2&&eq(av[1],"-l");if(ac>1&&!no&&!only)return 2;if(only){int f=open("/usr/share/misc/mascot",RD);return f<0?0:stream(f,1);}
 char host[64],vers[64],arch[32],cpu[128],up[96],mem[256],os[64];
 char*v[]={0,0,0,0,0,0,0,0,0};const char*label[]={"","os:","kernel:","arch:","cpu:","uptime:","memory:","shell:","procs:"};char userhost[128];
 char*u=getenv("USER");if(u&&get("/kern/hostname",host,64)>=0&&len(u)+len(host)+2<=128){copystr(userhost,128,u);int n=len(u);userhost[n++]='@';copystr(userhost+n,128-n,host);v[0]=userhost;}
 if(get("/etc/version",os,64)>=0)v[1]=os;if(get("/kern/version",vers,64)>=0)v[2]=vers;if(get("/kern/arch",arch,32)>=0)v[3]=arch;if(get("/kern/cpu",cpu,128)>=0)v[4]=value(cpu,"vendor");if(get("/kern/uptime",up,96)>=0)v[5]=value(up,"seconds");if(get("/kern/memory",mem,256)>=0)v[6]=value(mem,"allocated");v[7]=getenv("SHELL");
 int f=open("/proc",RD),count=0;if(f>=0){struct dirent d;while(readdir(f,&d)>0)count++;close(f);v[8]="";}
 char art[2048];int width=0;if(no||get("/usr/share/misc/mascot",art,sizeof(art))<0)art[0]=0;
 for(char*p=art;*p;){int n=0;while(*p&&*p!='\n')p++,n++;if(n>width)width=n;if(*p)p++;}
 char*p=art;for(int i=0;i<9||*p;i++){int n=0;while(*p&&*p!='\n'){send(1,p++,1);n++;}if(*p)p++;if(i<9&&v[i]){if(width)while(n++<width+2)put(1," ");put(1,label[i]);if(i){for(int j=len(label[i]);j<8;j++)put(1," ");}if(i==8)number(1,count);else put(1,v[i]);if(i==5)put(1," s");if(i==6)put(1," B");}nl();}return 0;}
int main(int ac,char**av){int r=PROGRAM(ac,av);return r;}
