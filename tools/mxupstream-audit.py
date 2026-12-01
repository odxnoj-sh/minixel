#!/usr/bin/env python3
"""Audit complete upstream sbase/Picolibc checkouts with MCC, without staging.
A compiler/linker success is not a runtime pass. No target GCC, fake syscalls,
network fetches, source changes, or default-userland changes are performed.
"""
import argparse, hashlib, json, re, subprocess, tempfile
from pathlib import Path
from mxlibc import ROOT, build, invoke


def source_id(root):
    try:
        return subprocess.check_output(['git','-C',str(root),'rev-parse','HEAD'],text=True,stderr=subprocess.DEVNULL).strip()
    except (subprocess.CalledProcessError,FileNotFoundError):
        return None


def inventory(root):
    s=(root/'Makefile').read_text()
    m=re.search(r'^BIN\s*[:?+]?=\s*\\\n((?:[^\n]*\\\n)*[^\n]*)',s,re.M)
    if not m:raise ValueError('unknown upstream BIN manifest')
    names=m.group(1).replace('\\',' ').split()
    if not names or len(names)!=len(set(names)) or any(not re.fullmatch(r'[a-zA-Z0-9_/-]+',x) or '..' in x.split('/') for x in names):
        raise ValueError('invalid command manifest')
    return names


def check(mcc,src,output,includes,defines=()):
    opts=[]
    for x in includes:opts.extend(('-I',x))
    for x in defines:opts.append('-D'+x)
    try:
        invoke(mcc,'-c',*opts,src,'-o',output)
        return {'compile':'ok','bytes':output.stat().st_size}
    except (RuntimeError,subprocess.TimeoutExpired) as e:
        output.unlink(missing_ok=True)
        return {'compile':'failed','diagnostic':str(e)[-4000:]}


def objpath(d,src):
    return d/(hashlib.sha256(str(src).encode()).hexdigest()[:24]+'.o')


def archive(mcc,d,name,objects):
    result=[]
    # MCC bounds a native archive to 256 entries and 2 MiB. Partition by
    # object size as well as count, so a rejected archive is never ignored.
    group=[];size=8
    def emit():
        if not group:return
        out=d/(name+'-'+str(len(result))+'.mxa')
        invoke(mcc,'--archive',*group,'-o',out);result.append(out)
    for p in objects:
        n=p.stat().st_size+4
        if group and (len(group)>=128 or size+n>1500000):emit();group=[];size=8
        group.append(p);size+=n
    emit();return result


def audit_sbase(root,mcc,crt,lib,d):
    names=inventory(root);inc=[ROOT/'libc/include',root];support={};objs=[]
    for sub in ('libutf','libutil'):
        for src in sorted((root/sub).glob('*.c')):
            out=objpath(d,src);info=check(mcc,src,out,inc)
            support[str(src.relative_to(root))]=info
            if info['compile']=='ok':objs.append(out)
            print('sbase support',src.relative_to(root),info['compile'],flush=True)
    archive_error=None
    try:libs=archive(mcc,d,'support',objs)
    except (RuntimeError,subprocess.TimeoutExpired) as e:libs=[];archive_error=str(e)[-4000:]
    commands={}
    for name in names:
        srcs=sorted((root/'make').glob('*.c')) if name=='make/make' else [root/(name+'.c')]
        record={'runtime':'not-run','sources':{}};commands[name]=record;out=[]
        if not srcs or any(not p.is_file() for p in srcs):
            record.update(compile='missing-source',link='not-run');print('sbase',name,'missing/generated source',flush=True);continue
        for src in srcs:
            o=objpath(d,src);info=check(mcc,src,o,inc)
            record['sources'][str(src.relative_to(root))]=info
            if info['compile']=='ok':out.append(o)
        record['compile']='ok' if len(out)==len(srcs) else 'failed';record['link']='not-run'
        if record['compile']=='ok' and archive_error is None:
            exe=d/('upstream-'+name.replace('/','-'))
            try:invoke(mcc,'--link',*out,*libs,crt,lib,'-o',exe);record.update(link='ok',bytes=exe.stat().st_size)
            except (RuntimeError,subprocess.TimeoutExpired) as e:record.update(link='failed',diagnostic=str(e)[-4000:]);exe.unlink(missing_ok=True)
        print('sbase',name,record['compile'],record['link'],flush=True)
    return {'commit':source_id(root),'inventory_count':len(names),'support':support,'archive_error':archive_error,'commands':commands}


def audit_pico(root,mcc,d,extra):
    # Include every C translation unit under libc/libm, including architecture
    # code. Architecture-specific sources are classified separately instead of
    # compiling ARM/RISC-V asm as i386. Generated configuration must be supplied
    # explicitly; never invent feature macros or substitute a host libc.
    if not (root/'libc').is_dir():raise ValueError('expected current Picolibc tree with libc/')
    result={};inc=[ROOT/'libc/include',*extra,root/'libc/include',root/'libm/include']
    for tree in ('libc','libm','libos','picocrt'):
        for src in sorted((root/tree).rglob('*.c')):
            rel=src.relative_to(root);parts=rel.parts
            if 'machine' in parts:
                i=parts.index('machine');arch=parts[i+1] if i+1<len(parts) else ''
                if arch not in ('i386','x86','x86_64'):
                    result[str(rel)]={'compile':'other-architecture','runtime':'not-run'};continue
            if 'tests' in parts or 'test' in parts:continue
            info=check(mcc,src,objpath(d,src),[src.parent,*inc]);info['runtime']='not-run';result[str(rel)]=info
            print('picolibc',rel,info['compile'],flush=True)
    return {'commit':source_id(root),'sources':result,'note':'Translation-unit audit, not a configured complete Picolibc build or library link.'}


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--sbase-source',type=Path);ap.add_argument('--picolibc-source',type=Path)
    ap.add_argument('--pico-include',action='append',type=Path,default=[])
    a=ap.parse_args()
    if not (a.sbase_source or a.picolibc_source):ap.error('provide at least one upstream checkout')
    parent=ROOT/'build/ports';parent.mkdir(parents=True,exist_ok=True)
    d=Path(tempfile.mkdtemp(prefix='upstream-audit-',dir=parent)).resolve();print('Audit output:',d,flush=True)
    sdk=d/'sdk';sdk.mkdir();mcc,crt,lib=build(sdk)
    data={'scope':'MCC compile/link feasibility only; no runtime verification, no staging'}
    if a.sbase_source:
        work=d/'sbase';work.mkdir();data['sbase']=audit_sbase(a.sbase_source.resolve(),mcc,crt,lib,work)
    if a.picolibc_source:
        work=d/'picolibc';work.mkdir();data['picolibc']=audit_pico(a.picolibc_source.resolve(),mcc,work,[x.resolve() for x in a.pico_include])
    report=d/'report.json';report.write_text(json.dumps(data,indent=2)+'\n')
    if 'sbase' in data:
        cmds=data['sbase']['commands'];print('sbase inventory:',len(cmds),'compiled:',sum(x['compile']=='ok' for x in cmds.values()),'linked:',sum(x['link']=='ok' for x in cmds.values()))
    if 'picolibc' in data:
        srcs=data['picolibc']['sources'];print('Picolibc inventory:',len(srcs),'compiled:',sum(x['compile']=='ok' for x in srcs.values()),'failed:',sum(x['compile']=='failed' for x in srcs.values()))
    print('Runtime verification: NOT RUN. Nothing staged. Report:',report)
if __name__=='__main__':main()
