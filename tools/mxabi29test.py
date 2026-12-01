#!/usr/bin/env python3
"""Verify ABI 29 -> 74 migration and the SDK actually staged in the root image."""
import re
from pathlib import Path
from mxlibc import verify_abi
R=Path(__file__).resolve().parent.parent
OLD='READ WRITE OPEN CLOSE FORK EXEC WAIT EXIT GETPID PIPE DUP CHDIR GETCWD STAT MKDIR UNLINK LINK READDIR SLEEP KILL CHMOD RMDIR SBRK ISATTY READY RENAME JOBCTL LSEEK MONOTICKS'.split()
def main():
    verify_abi()
    names=['READ']+[n.strip() for n in re.search(r'enum\s*\{\s*READ\s*=\s*1,(.*?)NSYS\s*\}',(R/'abi.h').read_text(),re.S)[1].split(',') if n.strip()]
    assert names[:29]==OLD and len(names)==74 and len(set(names))==74
    assert names[29:32]==['FSTAT','READDIRX','DIRREWIND'] and names[-1]=='ATOP'
    table=re.search(r'const char \*sysnames\[NSYS\]\s*=\s*\{(.*?)\};',(R/'kernel/info.c').read_text(),re.S)[1]
    assert re.findall(r'"([^"]*)"',table)==['']+[n.lower() for n in names]
    sdk=R/'libc/include'
    for p in sdk.rglob('*.h'):
        assert p.read_bytes()==(R/'root/usr/include'/p.relative_to(sdk)).read_bytes(),p
    for x in ('crt0.o','libc.mxa'):
        assert (R/'root/usr/lib'/x).is_file(),x
    assert not (R/'kernel/net.c').exists()
    print('ABI 74: all 29 legacy IDs, 45 appended IDs, trace table and staged headers PASS')
if __name__=='__main__':main()
