#!/usr/bin/env python3
"""Makes Assets/Panel from the two drawings of ~/SubverseLab/KUBBE_yeni_arayuz/3d (ciz.sh <dir> writes panel_off.png and panel_on.png).
    panel_assets.py [dir]      default ~/SubverseLab/KUBBE_yeni_arayuz/cizim"""
import os, sys
from PIL import Image
S = sys.argv[1] if len(sys.argv) > 1 else os.path.expanduser('~/SubverseLab/KUBBE_yeni_arayuz/cizim')
O = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'Assets', 'Panel')
for a, b in (('panel_off', 'panel'), ('panel_on', 'panel_on')):
    Image.open(f'{S}/{a}.png').convert('RGB').save(f'{O}/{b}.jpg', quality=92, subsampling=0)
    print(b, os.path.getsize(f'{O}/{b}.jpg') // 1000, 'kB')
