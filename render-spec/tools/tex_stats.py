#!/usr/bin/env python3
"""贴图通道体检：确认 ARM 打包方式（R=AO / G=Rough / B=Metal）与法线贴图 Y 方向。"""
import sys
import os
from PIL import Image, ImageStat


def stats(path):
    with Image.open(path) as im:
        fmt, size, mode = im.format, im.size, im.mode
        g = im.convert('RGB')
        means = ImageStat.Stat(g).mean
        extrema = g.split()
        chans = []
        for i, band in enumerate(extrema):
            lo, hi = band.getextrema()
            chans.append(f'{"RGB"[i]}:{means[i]:6.1f}[{lo}-{hi}]')
        print(f'{os.path.basename(path):52s} {fmt:4s} {size[0]}x{size[1]:<5} {mode:3s} ' + ' '.join(chans))


if __name__ == '__main__':
    for p in sys.argv[1:]:
        stats(p)
