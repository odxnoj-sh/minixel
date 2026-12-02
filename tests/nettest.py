import contextlib, socket, socketserver, ssl, subprocess, threading
from pathlib import Path
class Echo(socketserver.BaseRequestHandler):
    def handle(self):
        data=bytearray()
        while True:
            part=self.request.recv(4096)
            if not part:break
            data.extend(part)
        self.request.sendall(data)
class Http(socketserver.BaseRequestHandler):
    def handle(self):
        wire=b''
        while b'\r\n\r\n' not in wire:
            piece=self.request.recv(2048)
            if not piece:return
            wire+=piece
        if wire.startswith(b'GET /ca '):
            body=self.server.test_ca
            self.request.sendall(b'HTTP/1.0 200 OK\r\nContent-Length: '+str(len(body)).encode()+b'\r\n\r\n'+body)
        elif wire.startswith(b'GET /binary '):
            body=Path('build/bin/mcc').read_bytes()
            self.request.sendall(b'HTTP/1.0 200 OK\r\nContent-Length: '+str(len(body)).encode()+b'\r\n\r\n'+body)
        elif wire.startswith(b'GET /minixel HTTP/1.0\r\n'):
            self.request.sendall(b'HTTP/1.0 200 OK\r\nContent-Length: 20000\r\n\r\n'+b'x'*20000)
class DNS(socketserver.BaseRequestHandler):
    def handle(self):
        b,s=self.request
        if b[12:]==b'\x07minixel\x04test\0\0\1\0\1':
            s.sendto(b[:2]+bytes.fromhex('81800001000100000000')+b[12:]+bytes.fromhex('c00c000100010000001e0004')+bytes([10,0,2,2]),self.client_address)
        elif b'broken' in b:
            s.sendto(b[:2]+bytes.fromhex('81800001000100000000c00c'),self.client_address)
def network(Guest,tmp,expect,includes):
    with contextlib.ExitStack() as stack:
        ports=[]
        for cls,handler in [(socketserver.TCPServer,Echo),(socketserver.TCPServer,Http),(socketserver.UDPServer,DNS)]:
            srv=stack.enter_context(cls(('127.0.0.1',0),handler));threading.Thread(target=srv.serve_forever,daemon=True).start();stack.callback(srv.shutdown);ports.append(srv.server_address[1])
        socket_tests(Guest,tmp,expect)
        print("Native MCC socket loopback: PASS",flush=True)
        with Guest(tmp,8,network=True) as vm:
            expect(vm.prompt(),'')
            expect(vm.cmd('ifconfig -l'),'ether0 ethernet\n')
            includes(vm.cmd('dhclient ether0'),'10.0.2.15 255.255.255.0')
            expect(vm.cmd('route; cat /net/dns'),'10.0.2.2\n10.0.2.3\n')
            ping=vm.cmd('ping -c 3 10.0.2.2')
            for seq in range(1,4):includes(ping,f'64 bytes from 10.0.2.2 icmp_seq={seq} ttl=',' ms')
            includes(ping,'3 packets transmitted, 3 received, 0% packet loss')
            includes(vm.cmd('route -n'),'10.0.2.0 0.0.0.0 255.255.255.0 ether0','0.0.0.0 10.0.2.2')
            includes(vm.cmd('ifconfig'),'ether0','ether 52:54:','inet 10.0.2.15 netmask 255.255.255.0','link up')
            includes(vm.cmd('ping -c 0 10.0.2.2; echo $?'),'usage: ping','2\n')
            expect(vm.cmd(f'host minixel.test 10.0.2.2!{ports[2]}'),'10.0.2.2\n')
            expect(vm.cmd(f'host broken.test 10.0.2.2!{ports[2]}; echo $?'),'1\n')
            expect(vm.cmd(f'echo payload | nc 10.0.2.2 {ports[0]}'),'payload\n')
            n=len(b'HTTP/1.0 200 OK\r\nContent-Length: 20000\r\n\r\n')+20000
            expect(vm.cmd(f'httpget -i http://10.0.2.2:{ports[1]}/minixel | wc -c'),str(n)+'\n')
            expect(vm.cmd(f'httpget http://10.0.2.2:{ports[1]}/minixel | wc -c'),'20000\n')
            expect(vm.cmd(f'httpget -o /tmp/download http://10.0.2.2:{ports[1]}/binary && cmp /tmp/download /bin/mcc; echo $?'),'0\n')
            includes(vm.cmd('httpget https://minixel.test/; echo $?'),'httpget:', '2\n')
            expect(vm.cmd(f'host silent.test 10.0.2.2!{ports[2]}; echo $?'),'1\n')
            includes(vm.cmd('ifconfig 10.0.2.40 255.255.255.0; route 10.0.2.2; ping 10.0.2.2'),'1 packets transmitted, 1 received')
            includes(vm.cmd('netstat'),'connections 0\n','driver rtl8139')
            expect(vm.cmd('ifconfig ether0 dns 10.0.2.2; cat /net/ether0/dns; dhclient -r ether0; cat /net/ether0/ip'),'10.0.2.2\n0.0.0.0 0.0.0.0\n')
            vm.qmp('set_link',{'name':'ether0','up':False})
            includes(vm.cmd('sleep 1; ifconfig ether0'),'link down')
            vm.qmp('set_link',{'name':'ether0','up':True})
            includes(vm.cmd('dhclient ether0; ifconfig ether0'),'link up','lease bound')
            expect(vm.cmd('ls /net/tcp; ls /net/udp; ls /net/icmp'),'clone\nclone\nclone\n')
        print('Native RTL8139 IPv4/DHCP/DNS/ICMP/TCP/HTTP: PASS',flush=True)
        tls_tests(Guest,tmp,expect,includes,stack)

def socket_tests(Guest,tmp,expect):
    source = """#include <arpa/inet.h>
#include <poll.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <errno.h>
#include <sys/wait.h>
int main(void){
struct sockaddr_in a={0}; struct sockaddr *p=(struct sockaddr*)&a;
socklen_t n=sizeof(a); int f,g,h,i,status;
char c; a.sin_family=AF_INET;
struct addrinfo *res;
if(getaddrinfo("localhost","http",0,&res))return 14;
freeaddrinfo(res);
char noise[32];if(getentropy(noise,sizeof(noise)))return 15;
if(inet_pton(AF_INET,"127.0.0.1",&a.sin_addr)!=1)return 1;
f=socket(AF_INET,SOCK_DGRAM|SOCK_NONBLOCK,0);
if(f<0||bind(f,p,n)||getsockname(f,p,&n)||!a.sin_port)return 2;
if(recv(f,&c,1,0)!=-1||errno!=EAGAIN)return 3;
if(sendto(f,"x",1,0,p,n)!=1)return 4;
struct pollfd q={f,POLLIN,0};if(poll(&q,1,2000)!=1)return 5;
fd_set set;FD_ZERO(&set);FD_SET(f,&set);if(select(f+1,&set,0,0,0)!=1)return 13;
if(recvfrom(f,&c,1,0,p,&n)!=1||c!=120)return 6;
close(f);a.sin_port=0;
f=socket(AF_INET,SOCK_STREAM,0);
int one=1;if(setsockopt(f,IPPROTO_TCP,TCP_NODELAY,&one,sizeof(one)))return 16;
if(f<0||bind(f,p,n)||getsockname(f,p,&n)||listen(f,1))return 7;
for(i=0;i<10;i++){
int pid=fork();if(pid<0)return 8;
if(!pid){close(f);g=socket(AF_INET,SOCK_STREAM,0);
if(g<0||connect(g,p,n)||write(g,"z",1)!=1)_exit(9);
if(read(g,&c,1)!=1||c!=122)_exit(10);
_exit(0);}
h=accept(f,0,0);if(h<0||read(h,&c,1)!=1||write(h,&c,1)!=1)return 11;
close(h);if(waitpid(pid,&status,0)!=pid||status)return 12;
}return close(f);}
"""
    with Guest(tmp,64,cpu="max") as vm:
        vm.prompt()
        for i,line in enumerate(source.splitlines()):
            expect(vm.cmd("echo '"+line+"' "+('>' if not i else '>>')+' /tmp/s.c'),'')
        expect(vm.cmd('mcc -I /usr/include -c /tmp/s.c -o /tmp/s.o; echo $?'),'0\n')
        expect(vm.cmd('mcc --link /tmp/s.o /usr/lib/crt0.o /usr/lib/libc.mxa -o /tmp/s; echo $?'),'0\n')
        expect(vm.cmd('/tmp/s; echo $?'),'0\n')

def tls_tests(Guest,tmp,expect,includes,stack):
    tmp=Path(tmp)
    def openssl(*args):
        subprocess.run(['openssl',*args],cwd=tmp,check=True,capture_output=True)
    openssl('req','-x509','-newkey','rsa:2048','-nodes','-keyout','ca.key','-out','ca.pem',
            '-subj','/CN=MINIXEL test root','-days','2','-addext','basicConstraints=critical,CA:TRUE')
    openssl('x509','-in','ca.pem','-outform','DER','-out','ca.der')
    openssl('req','-new','-newkey','rsa:2048','-nodes','-keyout','leaf.key','-out','leaf.csr','-subj','/CN=minixel.test')
    (tmp/'ext').write_text('subjectAltName=DNS:minixel.test\nbasicConstraints=critical,CA:FALSE\n')
    def serve(days=None):
        srv=stack.enter_context(socketserver.ThreadingTCPServer(('127.0.0.1',0),Http))
        srv.test_ca=(tmp/'ca.der').read_bytes()
        if days is not None:
            openssl('x509','-req','-in','leaf.csr','-CA','ca.pem','-CAkey','ca.key','-set_serial','17',
                    '-extfile','ext','-days',str(days),'-out','leaf.pem')
            ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            ctx.load_cert_chain(tmp/'leaf.pem',tmp/'leaf.key')
            srv.socket=ctx.wrap_socket(srv.socket,server_side=True)
        threading.Thread(target=srv.serve_forever,daemon=True).start()
        stack.callback(srv.shutdown)
        return srv.server_address[1]
    plain,good,expired=serve(),serve(1),serve(0)
    with Guest(tmp,32,network=True,cpu='max') as vm:
        vm.prompt()
        includes(vm.cmd('dhclient ether0'),'10.0.2.15')
        expect(vm.cmd(f'httpget -o /tmp/ca http://10.0.2.2:{plain}/ca; echo $?'),'0\n')
        command='httpsget -C /tmp/ca -a 10.0.2.2'
        url=f'https://minixel.test:{good}/minixel'
        actual=vm.cmd(f'{command} {url} > /tmp/body; echo $?; wc -c < /tmp/body')
        if actual.startswith('142\n'):
            # Re-run only a faulting test to capture EIP, CR2 and error code.
            print('HTTPS page fault; raw guest trace:',flush=True)
            print(vm.cmd(f'trace -r {command} {url}'),flush=True)
        expect(actual,'0\n20000\n')
        for name,port in [('wrong.test',good),('minixel.test',expired)]:
            includes(vm.cmd(f'{command} https://{name}:{port}/minixel; echo $?'),'httpsget:', '1\n')
        includes(vm.cmd(f'httpsget -a 10.0.2.2 https://minixel.test:{good}/minixel; echo $?'),'httpsget:', '1\n')
