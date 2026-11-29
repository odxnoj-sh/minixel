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
	int clone, ctl, fd;char status[80];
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
	join(c->status,80,dir,"status");join(p, 80, dir, "ctl");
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
static int failure(const char*s,int rc){put(2,s);put(2,"\n");return rc;}
static int address(char*ip,char**mask){if(get("/net/ip",ip,64)<0)return -1;char*p=ip;while(*p&&*p!=' ')p++;if(!*p)return -1;*p++=0;*mask=p;return 0;}
static int device(const char*name,char*type){char dir[64],p[96];for(const char*s=name;*s;s++)if(*s=='/')return -1;return join(dir,64,"/net",name)||join(p,96,dir,"type")?-1:get(p,type,24);}
static int listif(int wireless){int f=open("/net",RD),count=0;struct dirent d;while(f>=0&&readdir(f,&d)>0){char t[24];if(device(d.name,t)<0||(wireless&&!eq(t,"wireless")))continue;put(1,d.name);put(1," ");put(1,t);put(1,"\n");count++;}if(f>=0)close(f);return count;}
CMD(wifi){if(ac>2||(ac==2&&!eq(av[1],"status")&&!eq(av[1],"scan")&&!eq(av[1],"connect")&&!eq(av[1],"disconnect")))return failure("usage: wifi [status|scan|connect|disconnect]",2);
 if(!listif(1))return failure("wifi: no wireless interface",1);
 return ac==1||eq(av[1],"status")?0:failure("wifi: operation unsupported",1);}
CMD(ifconfig){
 if(ac==2&&eq(av[1],"-l")){listif(0);return 0;}
 const char*name="ether0";if(ac==2||ac==4){name=av[1];char t[24];if(device(name,t)<0)return failure("ifconfig: unknown interface",1);av++;ac--;}
 char dir[64],path[80],ip[64],mac[32],state[64];if(join(dir,64,"/net",name))return 1;
 if(ac==1){join(path,80,dir,"addr");if(get(path,mac,32)<0)goto unavailable;
 join(path,80,dir,"ip");if(get(path,ip,64)<0)goto unavailable;char*mask=ip;while(*mask&&*mask!=' ')mask++;if(!*mask)goto unavailable;*mask++=0;
 join(path,80,dir,"status");if(get(path,state,64)<0)goto unavailable;
 put(1,name);put(1,"\n  ether ");put(1,mac);put(1,"\n  inet ");put(1,ip);put(1," netmask ");put(1,mask);put(1,"\n  ");put(1,state);put(1,"\n");return 0;}
 if(ac!=3)return failure("usage: ifconfig [interface] [address mask | dns resolver]",2);
 if(eq(av[1],"dns")){join(path,80,dir,"dns");if(set(path,av[2]))goto unavailable;return 0;}
 char config[64]="";join(path,80,dir,"ip");if(add(config,64,av[1])||add(config,64," ")||add(config,64,av[2])||set(path,config))goto unavailable;return 0;
unavailable:return failure("ifconfig: invalid configuration or interface unavailable",1);
}
CMD(route){
 if(ac==2&&eq(av[1],"-n")){char ip[64],*mask,gw[32];if(address(ip,&mask)||get("/net/route",gw,32)<0)return failure("route: interface unavailable",1);
 put(1,"Destination Gateway Netmask Interface\n");if(!eq(gw,"0.0.0.0")){put(1,"0.0.0.0 ");put(1,gw);put(1," 0.0.0.0 ether0\n");}
 if(!eq(ip,"0.0.0.0")){char*q=ip,*m=mask;for(int i=0;i<4;i++){uint a=0,b=0;while(*q>='0'&&*q<='9')a=a*10+*q++-'0';while(*m>='0'&&*m<='9')b=b*10+*m++-'0';number(1,a&b);if(i<3){put(1,".");q++;m++;}}put(1," 0.0.0.0 ");put(1,mask);put(1," ether0\n");}return 0;}
 if(ac==1)return show("/net/route")?failure("route: interface unavailable",1):0;if(ac!=2||!ipstr(av[1]))return failure("usage: route [-n | gateway]",2);return set("/net/route",av[1])?failure("route: cannot set gateway",1):0;
}
CMD(netstat)
{
	(void) ac;
	(void) av;
	return show("/kern/network");
}

CMD(dhclient){
 int release=ac>1&&eq(av[1],"-r");int index=1+release;
 if(ac>index+1)return failure("usage: dhclient [-r] [interface]",2);
 const char*name=ac>index?av[index]:"ether0";char type[24],dir[64],path[80],state[80];
 if(device(name,type)<0||join(dir,64,"/net",name)||join(path,80,dir,"ip")||join(state,80,dir,"status"))return failure("dhclient: unknown interface",1);
 if(set(path,release?"release":"dhcp"))return failure("dhclient: configuration failed",1);
 if(release)return 0;
 for(int i=0;i<120;i++){char status[64],ip[64];if(get(state,status,64)>0&&eq(status,"link up\nlease bound")&&get(path,ip,64)>0){put(1,ip);put(1,"\n");return 0;}S(SLEEP,10,0,0);}return failure("dhclient: lease timeout",1);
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

CMD(ping){
 int count=1;if(ac==4&&eq(av[1],"-c"))count=integer(av[2]);else if(ac!=2)count=0;
 if(count<1||count>65535)return failure("usage: ping [-c 1..65535] host",2);
 struct stat st;if(stat("/net/icmp/clone",&st)<0)return failure("ping: no supported network interface",1);
 char ip[16];if(resolve(av[ac-1],0,ip))return failure("ping: cannot resolve host",1);
 struct chan c;if(dial(&c,"icmp",ip,"1"))return failure("ping: cannot open ICMP connection",1);
 uchar payload[56]={0},reply[64];int sent=0,received=0;
 for(int i=0;i<count;i++){if(i)S(SLEEP,100,0,0);if(write(c.fd,payload,sizeof(payload))!=sizeof(payload)){failure("ping: send failed",1);break;}sent++;int n=read(c.fd,reply,sizeof(reply));
 if(n<8){failure("ping: no echo reply",1);continue;}received++;number(1,n);put(1," bytes from ");put(1,ip);put(1," icmp_seq=");number(1,u16(reply+6));
 char state[80];if(get(c.status,state,80)>0){char*p=state;while(*p){char*line=p;while(*p&&*p!='\n')p++;if(*p)*p++=0;if(line[0]=='t'&&len(line)>4){put(1," ttl=");put(1,line+4);}else if(line[0]=='r'&&len(line)>10){int t=integer(line+10);put(1,t?" time=":" time<");number(1,t?t*10:10);put(1," ms");}}}put(1,"\n");}
 done(&c);number(1,sent);put(1," packets transmitted, ");number(1,received);put(1," received");if(sent){put(1,", ");number(1,100*(sent-received)/sent);put(1,"% packet loss");}put(1,"\n");return !received;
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

static int prefix(const char*s,const char*t){while(*t){int a=*s++,b=*t++;if(a>='A'&&a<='Z')a+=32;if(a!=b)return 0;}return 1;}
static int response(int fd,int include,const char*file){
 char header[8192],data[1024];int h=0,n=0,k=0;
 while(h<4||header[h-4]!='\r'||header[h-3]!='\n'||header[h-2]!='\r'||header[h-1]!='\n'){
 if(k==n){n=read(fd,data,sizeof(data));k=0;if(n<=0)return 1;}if(h==8191||data[k]==0)return 1;header[h++]=data[k++];}
 header[h]=0;if(h<16||(!prefix(header,"http/1.0 ")&&!prefix(header,"http/1.1 "))||header[9]!='2'||header[10]<'0'||header[10]>'9'||header[11]<'0'||header[11]>'9')return 1;
 int total=-1;char*p=header;while(*p){char*line=p;while(*p&&*p!='\r')p++;if(*p!='\r'||p[1]!='\n')return 1;*p=0;
 if(prefix(line,"content-length:")){char*v=line+15;while(*v==' '||*v=='\t')v++;int size=integer(v);if(size<0||(total>=0&&total!=size))return 1;total=size;}
 if(prefix(line,"transfer-encoding:"))return 1;*p='\r';p+=2;}
 int out=file?open(file,WR|CREATE|TRUNC):1;if(out<0)return 1;int bad=include&&send(out,header,h)<0;
 while(!bad){int m=n-k;if(total>=0&&m>total)m=total;if(send(out,data+k,m)<0){bad=1;break;}if(total>=0){total-=m;if(!total)break;}n=read(fd,data,sizeof(data));k=0;if(n<=0){bad=n<0||total>0;break;}}
 if(file)close(out);return bad;
}
CMD(httpget)
{
	int headers=0,i=1;char *file=0;
 while(i<ac-1){if(eq(av[i],"-i"))headers=1;else if(eq(av[i],"-o")&&i+2<ac)file=av[++i];else return failure("usage: httpget [-i] [-o file] http://host/path",2);i++;}
 if(i!=ac-1)return failure("usage: httpget [-i] [-o file] http://host/path",2);
	const char *scheme = "http://";
	char *s = av[i];
	while (*scheme)
		if (*scheme++ != *s++)
			return failure("httpget: invalid plain HTTP URL",2);
	char host[128], port[8] = "80", ip[16];
	int n = 0;
	while (*s && *s != '/' && *s != ':') {
		if (n == 127 || *s < 33)
			return failure("httpget: invalid plain HTTP URL",2);
		host[n++] = *s++;
	}
	host[n] = 0;
	if (*s == ':') {
		s++;
		n = 0;
		while (*s >= '0' && *s <= '9') {
			if (n == 5)
				return failure("httpget: invalid plain HTTP URL",2);
			port[n++] = *s++;
		}
		port[n] = 0;
		if (!n)
			return failure("httpget: invalid plain HTTP URL",2);
	}
	if (*s && *s != '/')
		return failure("httpget: invalid plain HTTP URL",2);
	for (char *p = s; *p; p++)
		if (*p < 33)
			return failure("httpget: invalid plain HTTP URL",2);
	if (resolve(host, 0, ip))
		return failure("httpget: cannot resolve or connect",1);
	struct chan c;
	if (dial(&c, "tcp", ip, port))
		return failure("httpget: cannot resolve or connect",1);
	int r = put(c.fd, "GET ") || put(c.fd, *s ? s : "/") || put(c.fd, " HTTP/1.0\r\nHost: ")
	    || put(c.fd, host) || put(c.fd, "\r\nConnection: close\r\n\r\n") ;
 if(!r)r=response(c.fd,headers,file);
	done(&c);
	return r?failure("httpget: request, response or output failed",1):0;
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
