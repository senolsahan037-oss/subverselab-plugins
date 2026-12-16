"""Each knob's own mark on the tube: one preset kind, no dirt, then every knob alone (low / high). Run from the plug-in folder:
python3 tools/knob_grid.py out.png [VOICE|DRUMS|BASS|SYNTH]"""
import subprocess, sys, tempfile, os
from PIL import Image, ImageDraw, ImageFont
out, kind = sys.argv[1], (sys.argv[2] if len(sys.argv) > 2 else 'VOICE')
preset = dict(DRUMS=1, BASS=7, VOICE=13, SYNTH=19)[kind]; T = 'build/ui_snapshot_artefacts/Release/ui_snapshot'
zero = 'drive=0 bias=0 trace=0 pinch=0 crackle=0 grit=0 crush=0 jitter=0 jog=0 swing=0 out=0 mix=100'.split()
cases = ['', 'drive=30', 'drive=100', 'drive=70 bias=100', 'trace=30', 'trace=100', 'trace=80 tone=300', 'trace=80 tone=7000', 'pinch=30', 'pinch=100', 'crackle=30', 'crackle=100',
         'grit=30', 'grit=100', 'grit=80 mode=1', 'grit=80 mode=2 freq=600', 'grit=80 freq=200', 'grit=80 freq=11000', 'crush=30', 'crush=100', 'crush=100 down=1500', 'crush=100 bits=2', 'crush=100 down=3000 jitter=100', 'jog=100 drive=40',
         'out=-18', 'out=6', 'mix=30 drive=100', 'drive=100 bias=100 trace=100 pinch=100 crackle=100 grit=100 crush=100 down=500 bits=1 jitter=100 jog=100']
W, H, N = 345, 250, 6; rows = -(-len(cases) // N); sheet = Image.new('RGB', (W * N, H * rows), 'white'); dr = ImageDraw.Draw(sheet); font = ImageFont.truetype('Assets/Fonts/DejaVuSansMono-Bold.ttf', 12)
with tempfile.TemporaryDirectory() as d:
    for i, c in enumerate(cases):
        f = os.path.join(d, 'a.png')
        subprocess.run([T, '--out', f, '--scale', '2', '--beats', '14.9', '--bpm', '128', '--feed', f'reference/preset_in/{kind}.wav', f'preset={preset}', *zero, *c.split(), '--settle', '30'], stdout=subprocess.DEVNULL, check=True)
        x, y = i % N * W, i // N * H; sheet.paste(Image.open(f).convert('RGB').crop((60, 210, 750, 670)).resize((W, 230)), (x, y + 18))
        dr.text((x + 4, y + 2), 'all open' if len(c) > 60 else (c or 'no dirt'), 'black', font)
sheet.save(out)
