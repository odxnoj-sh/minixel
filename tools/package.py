import gzip,io,os,tarfile
from pathlib import Path
files=[Path(name) for name in ('Makefile','.gitignore','STATUS','README','abi.h','netabi.h')]
for directory,patterns in {'kernel':['*.S','*.c','*.h','*.ld'],'user':['*.S','*.c','*.h','*.ld'],'font':['NOTICE','courier.hex','BUNIX-NOTICE','bunix.hex'],'tools':['*.py'],'root':['etc/version','usr/share/architecture','usr/share/abi','usr/share/misc/mascot']}.items():
    for pattern in patterns:files.extend(Path(directory).glob(pattern))
files.extend(p for tree in ('vendor','port') for p in Path(tree).rglob('*') if p.is_file())
files.extend(Path('root/usr/share/man').glob('*'))
dest=Path('dist/minixel-source.tar.gz')
with dest.with_suffix('.tmp').open('wb') as raw,gzip.GzipFile(fileobj=raw,mode='wb',filename='',mtime=0) as gz,tarfile.open(fileobj=gz,mode='w|') as tar:
    for p in sorted(files):
        data=p.read_bytes()
        info=tarfile.TarInfo('minixel/'+p.as_posix())
        info.size=len(data);info.mode=0o644
        tar.addfile(info,io.BytesIO(data))
os.replace(dest.with_suffix('.tmp'),dest)
