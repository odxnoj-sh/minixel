import hashlib,json,os,re,select,shutil,socket,subprocess,tempfile,time,traceback
from pathlib import Path
from size import measure
iso=Path('dist/minixel.iso')
results=[]
def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()
class Guest:
    def __init__(self,temp,ram=16,disk=None,network=False):
        self.qpath=Path(temp)/'qmp'
        self.p=subprocess.Popen(['qemu-system-i386','-accel','tcg','-cpu','pentium3','-m',str(ram)+'M','-cdrom',str(iso),'-boot','d','-display','none','-monitor','none','-serial','stdio','-no-reboot','-qmp',f'unix:{self.qpath},server=on,wait=off']+(['-netdev','user,id=lan','-device','rtl8139,netdev=lan'] if network else ['-nic','none'])+(['-drive',f'file={disk},format=raw,if=ide,index=0'] if disk else []),stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL)
        self.sock=socket.socket(socket.AF_UNIX)
        for i in range(100):
            try:self.sock.connect(str(self.qpath));break
            except (FileNotFoundError,ConnectionRefusedError):time.sleep(.02)
        self.q=self.sock.makefile('rwb',buffering=0)
        self.q.readline()
        self.qmp('qmp_capabilities')
    def qmp(self,cmd,args=None):
        req={'execute':cmd}
        if args:req['arguments']=args
        self.q.write(json.dumps(req).encode()+b'\n')
        while True:
            msg=json.loads(self.q.readline())
            if 'error' in msg:raise RuntimeError(msg)
            if 'return' in msg:return msg['return']
    def prompt(self):
        out=b'';limit=time.monotonic()+20
        while not out.endswith(b'# '):
            remain=limit-time.monotonic()
            if remain<=0 or not select.select([self.p.stdout],[],[],remain)[0]:raise RuntimeError('prompt timeout '+repr(out[-300:]))
            data=os.read(self.p.stdout.fileno(),8192)
            if not data:raise RuntimeError('guest stopped '+repr(out[-300:]))
            out+=data
        return out[:-2].replace(b'\r',b'').decode('ascii')
    def cmd(self,line):
        self.p.stdin.write(line.encode()+b'\n');self.p.stdin.flush()
        out=self.prompt()
        if not out.startswith(line+'\n'):raise AssertionError(repr(out[:200]))
        return out[len(line)+1:]
    def __enter__(self):return self
    def __exit__(self,*exc):
        self.p.terminate()
        try:self.p.wait(timeout=2)
        except subprocess.TimeoutExpired:self.p.kill();self.p.wait()
        self.q.close();self.sock.close()
def test(name,fn):
    try:fn()
    except Exception as e:
        results.append({'test':name,'pass':False,'error':str(e)});raise
    results.append({'test':name,'pass':True})
def expect(actual,wanted):
    if actual!=wanted:raise AssertionError(f'expected {wanted!r}, got {actual!r}')
def includes(actual,*parts):
    for part in parts:
        if part not in actual:raise AssertionError(f'missing {part!r} in {actual!r}')
def cmdtest(name,line,want):
    test(name,lambda:expect(g.cmd(line),want))
def keyboard():
    for c in 'echo vga\n':
        code={' ':'spc','\n':'ret'}.get(c,c)
        g.qmp('human-monitor-command',{'command-line':'sendkey '+code+' 10'})
        time.sleep(.025)
    expect(g.prompt(),'echo vga\nvga\n')
    ppm=Path(tmp)/'vga.ppm'
    g.qmp('screendump',{'filename':str(ppm)})
    magic,dimensions,depth,pixels=ppm.read_bytes().split(b'\n',3)
    expect((magic,dimensions,depth),(b'P6',b'720 400',b'255'))
    glyphs=bytes.fromhex(Path('font/courier.hex').read_text())
    for col,ch in enumerate('echo vga',2):
        for y in range(16):
            row=0
            for x in range(8):
                i=3*(y*720+col*9+x)
                row=(row<<1)|bool(max(pixels[i:i+3]))
            expect(row,glyphs[(ord(ch)-32)*16+y])
def namespace():
    for path,names in [('/',('bin','dev','etc','home','kern','proc','tmp','usr')),('/bin',tuple(p.name for p in Path('build/bin').iterdir())),('/dev',('cons','null','zero','kbd','serial')),('/kern',('arch','boot','cpu','devices','files','frames','hostname','interrupts','memory','scheduler','storage','syscalls','trace','tracectl','uptime','version','power','rtc','heap','identity','limits','tracesummary','network'))]:
        expect(set(g.cmd('ls '+path).splitlines()),set(names))
    procs=g.cmd('ls /proc').splitlines()
    assert '1' in procs and '2' in procs and len(procs)==3
def inspect():
    for f,keys in {'cpu':['vendor ','signature '],'memory':['reserved ','allocated ','free '],'uptime':['ticks ','hz 100'],'scheduler':['switches '],'interrupts':['irq0 '],'syscalls':['read ','exec '],'files':['open_files '],'devices':['kbd i8042'],'boot':['e820_entries '],'storage':['state absent']}.items():
        includes(g.cmd('cat /kern/'+f),*keys)
    for f,keys in {'status':['pid 1\n','name init\n'],'maps':[' r user',' rw user'],'fd':['0 inode','1 inode','2 inode'],'cmdline':['/bin/init']}.items():includes(g.cmd('cat /proc/1/'+f),*keys)
    vals=dict(line.split() for line in g.cmd('mem').splitlines())
    assert int(vals['free'])+int(vals['allocated'])==int(vals['usable'])
    assert int(vals['usable'])+int(vals['reserved'])==int(vals['total'])
def fetch():
    out=g.cmd('fetch -n');includes(out,'root@minixel','os:','kernel:','arch:','cpu:','uptime:','memory:','shell:','procs:')
    art=Path('root/usr/share/misc/mascot')
    logo=art.read_text() if art.exists() else ''
    expect(g.cmd('fetch -l'),logo)
    full=g.cmd('fetch').splitlines()
    for row,line in zip(full,logo.splitlines()):assert row.startswith(line)
    includes('\n'.join(full),'root@minixel','i686','/bin/sh')
def tracing():
    t=g.cmd('trace -r /bin/ls /');includes(t,'bin\n','syscall_enter readdir','syscall_exit readdir 1 ','syscall_exit readdir 0 ',' exec ',' exit ')
    t=g.cmd('trace -r /bin/ls /missing');includes(t,'syscall_exit stat -1 ')
def text():
    expect(g.cmd("printf 'b\\na\\na\\n' > /tmp/lines; sort /tmp/lines | uniq"),'a\nb\n')
    expect(g.cmd('grep -n a /tmp/lines | tail -n 1'),'3:a\n')
    expect(g.cmd('head -n 2 /tmp/lines | wc -l'),'2\n')
    expect(g.cmd("echo 'a:b' | cut -d: -f2 | tr b z | tee /tmp/output"),'z\n')
    expect(g.cmd("printf 'abc\\nab1\\nzabc\\n' | grep '^ab[a-z]*$' | tr a-z A-Z"),'ABC\n')
    expect(g.cmd("printf 'a\\nthird\\n.\\nw /tmp/edited\\nq\\n' | ed; cat /tmp/edited"),'6\nthird\n')
    expect(g.cmd('cat /tmp/output | od'),'7a 0a \n')
def basic():
    expect(g.cmd('echo hello > /tmp/test; cat /tmp/test; cat /tmp/test | wc -c; echo hello > /dev/null'),'hello\n6\n')
    expect(g.cmd('mkdir /tmp/d; cd /tmp/d; pwd; echo text >a; ln a b; echo more >>b; cp a c; cmp b c && mv c d; cat d; rm a b d; cd /; rmdir /tmp/d; test -d /tmp/d || echo removed'),'/tmp/d\ntext\nmore\nremoved\n')
    expect(g.cmd('touch /tmp/ro; chmod 400 /tmp/ro; echo no >/tmp/ro; echo $?'),'redirection failed\n1\n')
    expect(g.cmd('cat /bin/sh | wc -c'),str(Path('build/bin/sh').stat().st_size)+'\n')
    expect(g.cmd('cat /dev/null | wc -c'),'0\n')
    expect(g.cmd('echo serial >/dev/serial'),'serial\n')
    t=g.cmd('ps; mem; uptime; uname; uname -m');includes(t,'1 /bin/init','allocated ','seconds ','MINIXEL\ni686\n')
def shell():
    expect(g.cmd('export MINIX=works; echo "$MINIX"\'!\'; false && echo bad; false || true; echo $?'),'works!\n0\n')
    expect(g.cmd("echo 'echo \"$MINIX\"' >/tmp/script; sh /tmp/script"),'works\n')
    expect(g.cmd('export PATH=/tmp; echo hidden; /bin/echo $?'),'echo: cannot execute\n127\n');expect(g.cmd('export PATH=/bin'),'')
def persist():
    disk=Path(tmp)/'home.img';shutil.copyfile('dist/minixel.img',disk)
    with Guest(tmp,8,disk) as vm:
        expect(vm.prompt(),'')
        expect(vm.cmd('mkdir /home/d; echo first >/home/d/a; ln /home/d/a /home/b; sync; echo second >/home/d/a; sync; echo uncommitted >/home/d/a; cat /kern/storage'),'state ready\nsubtree /home\ngeneration 2\ncapacity_bytes 1048576\n')
    with Guest(tmp,8,disk) as vm:
        expect(vm.prompt(),'');expect(vm.cmd('cat /home/b; echo linked >>/home/b; cat /home/d/a'),'second\nsecond\nlinked\n')
    with disk.open('r+b') as f:f.seek(2051*512);f.write(b'bad')
    with Guest(tmp,8,disk) as vm:
        expect(vm.prompt(),'');includes(vm.cmd('cat /home/b; cat /kern/storage'),'first\n','generation 1\n')
    with disk.open('r+b') as f:f.write(b'unknown')
    before=sha(disk)
    with Guest(tmp,8,disk) as vm:
        expect(vm.prompt(),'');includes(vm.cmd('cat /kern/storage; sync; echo $?'),'state unrecognized\n1\n')
    expect(sha(disk),before)
error=None
try:
    with tempfile.TemporaryDirectory(dir='build') as tmp:
        tmp=str(Path(tmp).resolve())
        with Guest(tmp) as g:
            test('silent BIOS ISO boot, 16 MiB',lambda:expect(g.prompt(),''))
            test('PS/2 command and native 80x25 Courier glyph pixels',keyboard)
            test('root, executable, device, kernel and process directories',namespace)
            test('runtime inspection and memory accounting',inspect)
            test('redirection, pipes, files, links, permissions and native commands',basic)
            test('shell environment, PATH, quotes, status, scripts and conditionals',shell)
            test('text processing pipelines',text)
            test('trace real syscall entry, success, EOF and failure',tracing)
            test('installed manuals',lambda:includes(g.cmd('man ls; man ping; man uname; man missing; echo $?'),'ls [-al]','ping [-c count]','uname [-a | -m]','man: no entry','1\n'))
            cmdtest('pathname expansion and quoting',"mkdir /tmp/glob; cd /tmp/glob; touch ba aa .hidden; echo ?a; echo '*' b* z*; cd /","aa ba\n* ba z*\n")
            test('fetch modes, artwork availability and runtime fields',fetch)
            cmdtest('ring 3, isolation faults, blocked pipe, preemption, process lifetime, frame reclamation, fd snapshots, kill and malformed ELF','check','CPL3 protection fork wait allocation reclamation snapshots descriptors preemption kill ELF validation passed\n')
            cmdtest('heap allocation, cross-page access and physical exhaustion rollback','check heap','heap and OOM rollback passed\n')
            cmdtest("shell stdin, brace expansion and native identity", "export V=ok; echo 'echo ${V}' | sh; whoami", "ok\nroot\n")
            test('trace summary and concise result',lambda:includes(g.cmd('trace -s true; trace true'),'exec 1','exec('))
            test('process self and RTC',lambda:includes(g.cmd('cat /proc/self/maps; date'),'0x40000000','-'))
        from nettest import network
        test('8 MiB RTL8139 DHCP, ARP, IPv4, ICMP, UDP DNS, TCP echo, HTTP, timeout and slot reclamation',lambda:network(Guest,tmp,expect,includes))
        test('8 MiB boots, explicit commits, hardlink restore, damaged-bank fallback and unrecognized disk protection',persist)
except Exception as e:
    error=e;traceback.print_exc()
finally:
    report={'iso_sha256':sha(iso),'qemu':subprocess.check_output(['qemu-system-i386','--version'],text=True).splitlines()[0],'results':results,'passed':error is None,'bytes':measure()}
    Path('dist/test-results.json').write_text(json.dumps(report,indent=2)+'\n')
if error:raise SystemExit(1)
print(f'{len(results)} acceptance groups passed')
