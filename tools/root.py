from pathlib import Path
import os, struct, sys

dest = Path(sys.argv[1])
bins = [Path(p) for p in sys.argv[2:]]
if not bins:
    raise SystemExit("root image requires an explicit executable manifest")
entries = [("/bin/" + p.name, p) for p in bins]
entries += [("/" + p.relative_to("root").as_posix(), p)
            for p in Path("root").rglob("*") if p.is_file()]
seen = set()
tmp = dest.with_suffix(".new")
with tmp.open("wb") as f:
    for name,p in sorted(entries):
        data = p.read_bytes()
        encoded = name.encode()
        if name in seen or len(encoded) >= 64 or len(data) > 32*4096:
            raise ValueError(f"invalid root entry: {name}")
        seen.add(name)
        f.write(struct.pack("<I64s",len(data),encoded)+data)
os.replace(tmp,dest)
