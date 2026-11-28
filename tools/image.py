from pathlib import Path
import struct,sys
p=Path(sys.argv[1])
with p.open('xb') as f:
    f.write(b'MINIXEL HOME SNAPSHOT 1\0'.ljust(32,b'\0')+struct.pack('<II',4099,2049))
    f.truncate(4099*512)
