import pathlib, subprocess, tempfile, sys
font=pathlib.Path(sys.argv[1]).resolve()
data=font.read_bytes()
at=0
ps=''
while data[at:at+2] != bytes([128,3]):
    typ=data[at+1]
    n=int.from_bytes(data[at+2:at+6],'little')
    segment=data[at+6:at+6+n]
    ps+=(segment.hex()+'\n' if typ==2 else segment.decode('latin1'))
    at+=6+n
ps+='\n/Courier10PitchBT-Roman findfont 13 scalefont setfont\n'
for i in range(32,127):
    ps+=f'0 {(126-i)*16+4} moveto <{i:02x}> show\n'
ps+='showpage\n'
with tempfile.TemporaryDirectory() as tmp:
    p=pathlib.Path(tmp)/'font.pbm'
    subprocess.run(['gs','-q','-dBATCH','-dNOPAUSE',f'--permit-file-read={font}','-sDEVICE=pbmraw','-r72','-g8x1520',f'-sOutputFile={p}','-'],input=ps.encode(),check=True)
    data=p.read_bytes().split(b'8 1520\n')[-1]
    assert len(data)==1520 and any(data)
    for i in range(95): print(data[i*16:i*16+16].hex())
