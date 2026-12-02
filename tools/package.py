import gzip,io,os,tarfile
from pathlib import Path
files=[Path(name) for name in ('Makefile','.gitignore','STATUS','README','README.md','DEVELOPMENT-ABI74','KERNEL-CAPACITY','abi.h','netabi.h')]
for directory,patterns in {'kernel':['*.S','*.c','*.h','*.ld'],'user':['*.S','*.c','*.h','*.ld'],'font':['NOTICE','courier.hex','BUNIX-NOTICE','bunix.hex'],'tools':['*.py'],'tests':['*.py','README.md']}.items():
    for pattern in patterns:files.extend(Path(directory).glob(pattern))
files.extend(p for p in Path('root').rglob('*') if p.is_file() and p.as_posix() not in ('root/usr/share/fonts/terminal.mxf','root/usr/share/fonts/fixedsys.mxf','root/usr/share/custom-wallpaper.ppm','root/usr/share/rice-wallpaper.ppm','root/usr/share/misc/mascot'))
files.extend(p for p in Path('libc').rglob('*') if p.is_file())
# MINIXEL base port source inventory
files.extend(p for tree in ('libc','ports','vendor','port') for p in Path(tree).rglob('*') if p.is_file() and not p.is_symlink())
files.extend(Path(p) for p in ('root/usr/share/picolibc-license','root/usr/share/sbase-license'))
files = sorted(set(files))
dest=Path('dist/minixel-source.tar.gz')
with dest.with_suffix('.tmp').open('wb') as raw,gzip.GzipFile(fileobj=raw,mode='wb',filename='',mtime=0) as gz,tarfile.open(fileobj=gz,mode='w|') as tar:
    for p in sorted(files):
        data=p.read_bytes()
        info=tarfile.TarInfo('minixel/'+p.as_posix())
        info.size=len(data);info.mode=0o755 if p.stat().st_mode & 0o111 else 0o644
        tar.addfile(info,io.BytesIO(data))
os.replace(dest.with_suffix('.tmp'),dest)
