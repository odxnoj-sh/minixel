import contextlib, socket, socketserver, struct, threading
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
        if wire.startswith(b'GET /binary '):
            body=Path('build/bin/true').read_bytes()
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
        with Guest(tmp,8,network=True) as vm:
            expect(vm.prompt(),'')
            expect(vm.cmd('ifconfig -l; wifi status; echo $?'),'ether0 ethernet\nwifi: no wireless interface\n1\n')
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
            expect(vm.cmd(f'httpget -o /tmp/download http://10.0.2.2:{ports[1]}/binary && cmp /tmp/download /bin/true; echo $?'),'0\n')
            includes(vm.cmd('httpget https://minixel.test/; echo $?'),'httpget:', '2\n')
            expect(vm.cmd(f'host silent.test 10.0.2.2!{ports[2]}; echo $?'),'1\n')
            includes(vm.cmd('ifconfig 10.0.2.40 255.255.255.0; route 10.0.2.2; ping 10.0.2.2'),'1 packets transmitted, 1 received')
            includes(vm.cmd('netstat'),'connections 0\n','driver rtl8139')
            expect(vm.cmd('ifconfig ether0 dns 10.0.2.2; cat /net/ether0/dns; dhclient -r ether0; cat /net/ether0/ip'),'10.0.2.2\n0.0.0.0 0.0.0.0\n')
            vm.qmp('set_link',{'name':'lan','up':False})
            includes(vm.cmd('sleep 1; ifconfig ether0'),'link down')
            vm.qmp('set_link',{'name':'lan','up':True})
            includes(vm.cmd('dhclient ether0; ifconfig ether0'),'link up','lease bound')
            expect(vm.cmd('ls /net/tcp; ls /net/udp; ls /net/icmp'),'clone\nclone\nclone\n')
