#!/usr/bin/env python3
"""Convert a host image into a bounded MINIXEL P6 wallpaper."""
import argparse
from pathlib import Path

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('input', type=Path)
    p.add_argument('output', type=Path)
    p.add_argument('--size', default='256x144', help='WxH, maximum 320 per side and 43200 pixels')
    a = p.parse_args()
    try:
        w, h = map(int, a.size.lower().split('x'))
    except ValueError:
        p.error('size must be WxH')
    if not (1 <= w <= 320 and 1 <= h <= 320 and w*h <= 43200):
        p.error('unsupported wallpaper size')
    if a.input.resolve() == a.output.resolve():
        p.error('input and output must be different files')
    try:
        from PIL import Image, ImageOps
    except ImportError:
        p.error('Pillow is required on the host (Debian: apt install python3-pil)')
    with Image.open(a.input) as image:
        image = ImageOps.fit(ImageOps.exif_transpose(image).convert('RGB'), (w,h), method=Image.Resampling.LANCZOS)
        data = f'P6\n{w} {h}\n255\n'.encode() + image.tobytes()
    if len(data) > 131072:
        p.error('wallpaper exceeds native file limit')
    # Refuse to clobber an existing file unless the user deletes it first.
    with a.output.open('xb') as f:
        f.write(data)
    print(f'{a.output}: {w}x{h}, {len(data)} bytes')

if __name__ == '__main__':
    main()
