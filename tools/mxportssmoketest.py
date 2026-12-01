#!/usr/bin/env python3
"""Native QEMU smoke test for non-default sbase commands.

Build the test image with `make SBASE_SMOKE=1 iso`; the aliases are staged as
/bin/sbase-<name> by the Makefile.  This is a smoke test, not a conformance
certificate.
"""
import argparse, hashlib, os, select, shutil, subprocess, time
from pathlib import Path
ROOT = Path(__file__).resolve().parent.parent


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.parse_args()
    iso = ROOT / 'dist/minixel.iso'
    if not iso.is_file():
        raise SystemExit('Build dist/minixel.iso with SBASE_SMOKE=1 first')
    if not shutil.which('qemu-system-i386'):
        raise SystemExit('QEMU missing: native smoke test NOT RUN')
    p = subprocess.Popen(['qemu-system-i386', '-accel', 'tcg', '-cpu', 'pentium3',
                          '-m', '128M', '-cdrom', str(iso), '-boot', 'd',
                          '-display', 'none', '-monitor', 'none', '-serial', 'stdio',
                          '-no-reboot', '-nic', 'none'],
                         stdin=subprocess.PIPE, stdout=subprocess.PIPE)

    def prompt():
        b = b''
        deadline = time.monotonic() + 180
        while not b.endswith(b'# '):
            left = deadline - time.monotonic()
            if left <= 0 or not select.select([p.stdout], [], [], left)[0]:
                raise RuntimeError('guest timeout ' + repr(b[-600:]))
            x = os.read(p.stdout.fileno(), 8192)
            if not x:
                raise RuntimeError('guest stopped ' + repr(b[-600:]))
            b += x
            if len(b) > 1024 * 1024:
                raise RuntimeError('excessive output')
        return b[:-2].replace(b'\r', b'').decode('ascii', 'replace')

    def cmd(s):
        p.stdin.write((s + '\n').encode())
        p.stdin.flush()
        out = prompt()
        assert out.startswith(s + '\n'), (s, out)
        return out[len(s) + 1:]

    def expect(s, w):
        got = cmd(s)
        assert got == w, (s, got, w)

    def contains(s, *parts):
        got = cmd(s)
        for part in parts:
            assert part in got, (s, part, got)
        return got

    try:
        prompt()
        expect('echo one > /tmp/sm', '')
        expect('echo two >> /tmp/sm', '')
        expect('mkdir /tmp/sd', '')
        expect('echo inside > /tmp/sd/f', '')
        expect('echo a:b:c > /tmp/sc', '')

        contains('sbase-cal 3 2024; echo $?', 'March 2024', '31', '0\n')
        expect('sbase-chmod 640 /tmp/sm; echo $?', '0\n')
        contains('sbase-ls -l /tmp/sm', '-rw-r-----')
        expect('sbase-cp /tmp/sm /tmp/sm2; echo $?', '0\n')
        expect('sbase-cmp /tmp/sm /tmp/sm2; echo $?', '0\n')
        expect('sbase-find /tmp/sd; echo $?', '/tmp/sd\n/tmp/sd/f\n0\n')
        expect('sbase-ls -1 /tmp/sd; echo $?', 'f\n0\n')
        expect('sbase-sed -n 2p /tmp/sm; echo $?', 'two\n0\n')
        expect('sbase-sort -r /tmp/sm; echo $?', 'two\none\n0\n')
        expect('sbase-tar -cf /tmp/t.tar /tmp/sm; echo $?', '0\n')
        contains('sbase-tar -tf /tmp/t.tar; echo $?', '/tmp/sm', '0\n')
        expect('echo a b | sbase-xargs echo; echo $?', 'a b\n0\n')
        expect('sbase-od -An -tx1 /tmp/sm; echo $?',
               '   6f  6e  65  0a  74  77  6f  0a\n \n0\n')
        expect('sbase-cut -d: -f2 /tmp/sc; echo $?', 'b\n0\n')
        expect('cat /tmp/sm | sbase-tr a-z A-Z; echo $?', 'ONE\nTWO\n0\n')
        expect('sbase-date -u -d 0 +%Y-%m-%d; echo $?', '1970-01-01\n0\n')
        expect('sbase-uname -s; echo $?', 'MINIXEL\n0\n')
        expect('echo 2 3 + p | sbase-dc; echo $?', '5\n0\n')
        expect("sbase-printf '%s %d\\n' hello 42; echo $?", 'hello 42\n0\n')
        expect('sbase-test -f /tmp/sm; echo $?', '0\n')
        expect('export PATH=/bin; sbase-which sbase-ls; echo $?', '/bin/sbase-ls\n0\n')
        contains('sbase-dd if=/tmp/sm of=/tmp/dd bs=4 count=2; echo $?', '0\n')
        expect('sbase-cmp /tmp/sm /tmp/dd; echo $?', '0\n')
        expect('cd /tmp; sbase-uuencode -m /tmp/sm name > /tmp/uu; echo $?', '0\n')
        expect('sbase-uudecode /tmp/uu; echo $?', '0\n')
        expect('sbase-cmp /tmp/sm /tmp/name; echo $?', '0\n')
        expect('sbase-mkdir /tmp/newdir; echo $?', '0\n')
        expect('sbase-mv /tmp/sm2 /tmp/newdir/m; echo $?', '0\n')
        expect('sbase-cmp /tmp/sm /tmp/newdir/m; echo $?', '0\n')
        expect('sbase-ln -s /tmp/sm /tmp/sl; echo $?', '0\n')
        expect('sbase-readlink /tmp/sl; echo $?', '/tmp/sm\n0\n')
        for name in ('md5', 'sha1', 'sha256'):
            digest = hashlib.new(name, b'one\ntwo\n').hexdigest()
            expect(f'sbase-{name}sum /tmp/sm; echo $?', f'{digest}  /tmp/sm\n0\n')
        expect('sbase-getconf ARG_MAX; echo $?', '1536\n0\n')
        expect('sbase-rev /tmp/sm; echo $?', 'eno\nowt\n0\n')
        contains('sbase-chmod 640 /tmp/missing; echo $?',
                 'stat /tmp/missing', 'No such file', '1\n')
        print('Native non-default sbase smoke: filesystem, text, archive, '
              'process and error scenarios PASS', flush=True)
    finally:
        p.terminate()
        try:
            p.wait(timeout=3)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()


if __name__ == '__main__':
    main()
