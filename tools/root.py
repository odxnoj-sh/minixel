from pathlib import Path
import struct, sys
with open(sys.argv[1],'wb') as f:
    for base in ['build/bin','root']:
        for p in sorted(Path(base).rglob('*')):
            if p.is_file():
                name='/'+('bin/'+p.name if base=='build/bin' else p.relative_to(base).as_posix())
                data=p.read_bytes()
                assert len(name)<64
                f.write(struct.pack('<I64s',len(data),name.encode())+data)
