#!/usr/bin/env python3
"""Enable a reversible sbase default userland in the MINIXEL Makefile.
Run only after testing the staged sbase-* executables in a disposable guest.
Default is preview; --apply backs up and edits the Makefile.
"""
import argparse,difflib,os,re,tempfile,shutil
from pathlib import Path
from mxports import SBASE_DEFAULT as SBASE,ROOT
SBASE_BASE=SBASE[:10]

MARK='# MINIXEL sbase default selection'
RULE='''# MCC-built default commands; no target GCC fallback.
ifeq ($(SBASE_DEFAULT),1)
$(SBASE_BINS) &: user/mcc.c $(shell find libc ports/sbase -type f) tools/mxports.py tools/mxlibc.py tools/mxlibctest.py tools/mxbase_r2test.py tools/mccemu.py tools/editorcompilertest.py Makefile
	python3 tools/mxports.py --only sbase --output-dir build/sbase
build/root: $(SBASE_BINS)
endif
'''
def filter_extras(s):
    marker='# sbase overrides matching extra utilities'
    if marker not in s:
        m=re.search(r'^EXTRABINS\s*[:?+]?=[^\n]*$',s,re.M)
        if m:
            block='\n'+marker+'\nifeq ($(SBASE_DEFAULT),1)\nEXTRABINS := $(filter-out $(addprefix build/bin/,$(SBASE_COMMANDS)),$(EXTRABINS))\nendif'
            s=s[:m.end()]+block+s[m.end():]
    dep='tools/mxbase_r2test.py tools/mxbase_moretest.py tools/mxbase_finish_test.py'
    s=s.replace('tools/mxbase_r2test.py tools/mccemu.py',dep+' tools/mccemu.py')
    s=s.replace('tools/mxlibctest.py tools/mccemu.py','tools/mxlibctest.py '+dep+' tools/mccemu.py')
    return s

def modify(s):
    if MARK in s:
        old='SBASE_COMMANDS = '+' '.join(SBASE_BASE)
        new='SBASE_COMMANDS = '+' '.join(SBASE)
        if new+'\n' in s:return filter_extras(s)
        line=re.search(r'^SBASE_COMMANDS = (.*)$',s,re.M)
        if not line or not set(line[1].split())<=set(SBASE) or not set(SBASE_BASE)<=set(line[1].split()):raise ValueError('unknown existing sbase manifest; no changes')
        s=s[:line.start()]+new+s[line.end():]
        return filter_extras(s.replace('tools/mxlibctest.py tools/mccemu.py','tools/mxlibctest.py tools/mxbase_r2test.py tools/mccemu.py'))
    if s.count('BINS=$(addprefix build/bin/,$(PROGRAMS))')!=1:
        raise ValueError('unknown BINS definition; no changes')
    m=re.search(r'^PROGRAMS\s*[:?]?=\s*([^\n\\]+)$',s,re.M)
    if not m or not set(SBASE_BASE)<=set(m.group(1).split()):
        raise ValueError('unknown PROGRAMS manifest; no changes')
    insert=MARK+'\nSBASE_DEFAULT ?= 1\nSBASE_COMMANDS = '+' '.join(SBASE)+'\nifeq ($(SBASE_DEFAULT),1)\nPROGRAMS := $(filter-out $(SBASE_COMMANDS),$(PROGRAMS))\nSBASE_BINS = $(addprefix build/sbase/,$(SBASE_COMMANDS))\nendif\n'
    s=s[:m.end()]+'\n'+insert+s[m.end():]
    matches=list(re.finditer(r'^\s*python3 tools/root\.py \$@[^\n]*$',s,re.M))
    if len(matches)!=1 or '$(BINS)' not in matches[0].group():
        raise ValueError('unknown root manifest; no changes')
    i=matches[0].end();s=s[:i]+' $(SBASE_BINS)'+s[i:]
    # Changing the flag must invalidate the root archive even if both sets
    # of executable files are older than the last archive.
    if not re.search(r'^build/root:\s',s,re.M):raise ValueError('missing root rule')
    s+='\n'+RULE+'''\n.PHONY: mxbase-force
build/mxbase-config: mxbase-force | build
	@printf '%s\\n' '$(SBASE_DEFAULT)' > $@.new
	@cmp -s $@.new $@ && rm $@.new || mv $@.new $@
build/root: build/mxbase-config
'''
    return filter_extras(s)

def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--apply',action='store_true');a=ap.parse_args()
    p=ROOT/'Makefile'
    if p.is_symlink():raise SystemExit('unsafe Makefile')
    for n in SBASE:
        if (ROOT/'root/bin'/n).exists():raise SystemExit('duplicate root/bin/'+n+'; no changes')
    old=p.read_text();new=modify(old)
    if old==new and not any((ROOT/'root/bin'/('sbase-'+n)).exists() for n in SBASE):print('Already enabled; use SBASE_DEFAULT=0 for the original utilities.');return
    print(''.join(difflib.unified_diff(old.splitlines(True),new.splitlines(True),fromfile='Makefile',tofile='Makefile')))
    if not a.apply:print('Preview only. After guest regression, pass --apply.');return
    aliases=[]
    for n in SBASE:
        q=ROOT/'root/bin'/('sbase-'+n)
        if q.is_symlink() or (q.exists() and not q.is_file()):raise SystemExit('unsafe '+str(q))
        if q.exists():
            if not q.read_bytes().startswith(b'\x7fELF\x01\x01\x01'):raise SystemExit('not an ELF32 candidate: '+str(q))
            aliases.append(q)
    (ROOT/'local').mkdir(exist_ok=True)
    d=Path(tempfile.mkdtemp(prefix='base-default-backup-',dir=ROOT/'local'));shutil.copy2(p,d/'Makefile')
    for q in aliases:shutil.copy2(q,d/q.name)
    with tempfile.NamedTemporaryFile(dir=ROOT,delete=False) as f:t=Path(f.name);f.write(new.encode())
    removed=[];changed=False
    try:
        t.chmod(p.stat().st_mode&0o777);os.replace(t,p);changed=True
        for q in aliases:q.unlink();removed.append(q)
    except Exception:
        if changed:shutil.copy2(d/'Makefile',p)
        for q in removed:shutil.copy2(d/q.name,q)
        raise
    finally:t.unlink(missing_ok=True)
    print('Staged aliases backed up and removed:',len(aliases))
    print('Default enabled; backup:',d/'Makefile')
    print('Build and run full QEMU acceptance; use make SBASE_DEFAULT=0 to compare.')
if __name__=='__main__':main()
