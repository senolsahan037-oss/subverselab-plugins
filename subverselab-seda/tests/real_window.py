#!/usr/bin/env python3
"""The Standalone in its real window on this Mac's screen, without the owner's mouse, sound, settings or network.

    python3 tests/real_window.py <folder> [minutes to wait, default 40] [folder with the headless pictures, default <folder>/ui]
    python3 tests/real_window.py --again <folder> [folder with the headless pictures]        only compares the pictures that are already in <folder>, opens nothing

Start it WITHOUT heavy.py: it waits by itself until nobody has touched mouse or keyboard for two minutes (screen on and not locked, OBS not open) and only then asks the queue for its turn.
Then it opens a copy of build-connect's Standalone in front, with a home folder of its own and no audio device, once as on a first start (75 %), once at SIZE 100 and once at SIZE 60 (about 12 s in all), takes each window's
picture by the window's id, checks that the whole window lies inside the usable part of a screen, compares the panel with the headless picture (ui_snapshot) and quits it.
Pictures and window.txt land in <folder>. Exit code 0 passed, 1 failed, 3 no quiet moment came."""
import os, re, shutil, struct, subprocess, sys, tempfile, time
import AppKit, Quartz
P = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
APP = f"{P}/build-connect/Seda_artefacts/Release/Standalone/SEDA.app"
HEAVY = f"{P}/../subverselab-plugin-common/tools/heavy.py"
TABLE = ".ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+"   # juce::MemoryBlock::toBase64Encoding
QUIET = 120.0
SHOTS = (("first_start", None, "v2_opened75"), ("size100", 100, "v2_opened100"), ("size60", 60, "v2_opened60"))   # name, SIZE in its settings, headless picture
ICON = (1492, 772, 48, 34)   # the SubverseLab icon on the panel, x, y, w, h in units of 1600 x 840
SIGN = (1318, 793, 78, 26)   # the SIGN IN key: there in the program (a first start is in its 30 days), not in the headless pictures (their SEDA counts as signed in)


def idle():
    """seconds since the last touch of mouse or keyboard; 0 when a window must not be opened now"""
    session = Quartz.CGSessionCopyCurrentDictionary() or {}
    if session.get("CGSSessionScreenIsLocked") or Quartz.CGDisplayIsAsleep(Quartz.CGMainDisplayID()): return 0.0
    if any((a.localizedName() or "").startswith("OBS") for a in AppKit.NSWorkspace.sharedWorkspace().runningApplications()): return 0.0
    m = re.search(r'"HIDIdleTime" = (\d+)', subprocess.run(["ioreg", "-c", "IOHIDSystem"], capture_output=True, text=True, errors="replace").stdout)
    return int(m.group(1)) / 1e9 if m else 0.0


def encode(data):
    n = int.from_bytes(data, "little")
    return f"{len(data)}." + "".join(TABLE[n >> 6 * i & 63] for i in range((len(data) * 8 + 5) // 6))


def decode(text):
    size, chars = text.split(".", 1); n = 0
    for i, c in enumerate(chars): n |= TABLE.index(c) << 6 * i
    return (n & (1 << 8 * int(size)) - 1).to_bytes(int(size), "little")


def usable():
    """the usable part of every screen (without menu bar and dock), top-left origin as the window list has it"""
    main = AppKit.NSScreen.screens()[0].frame().size.height; out = []
    for s in AppKit.NSScreen.screens():
        v = s.visibleFrame(); out.append((v.origin.x, main - v.origin.y - v.size.height, v.size.width, v.size.height, s.backingScaleFactor()))
    return out


def program(app):
    """the running program of this one bundle (the test's own copy), or None"""
    AppKit.NSRunLoop.currentRunLoop().runUntilDate_(AppKit.NSDate.dateWithTimeIntervalSinceNow_(0.05))   # or the list below stays as it was
    return next((a for a in AppKit.NSWorkspace.sharedWorkspace().runningApplications() if a.bundleURL() is not None and os.path.realpath(a.bundleURL().path()) == os.path.realpath(app)), None)


def windows(pid): return [w for w in Quartz.CGWindowListCopyWindowInfo(Quartz.kCGWindowListOptionOnScreenOnly, Quartz.kCGNullWindowID) if w["kCGWindowOwnerPID"] == pid and w["kCGWindowLayer"] == 0]


def compare(check, name, shot, picture, headless):
    """The panel in the picture of the window against the headless one: groups of 7 x 7 dots, every dot by itself, and the dots of the icon. The groups alone let a ragged icon pass (22 Dec 2026: 8.9
    of 255 in a group, 131 in a dot). Single dots at the round corners of the foot keys differ by up to 38: the system draws those lines, into a window a little differently from into memory."""
    import io
    import numpy as np
    from PIL import Image, ImageCms
    im = Image.open(shot); profile = im.info.get("icc_profile"); im = im.convert("RGB")
    if profile: im = ImageCms.profileToProfile(im, ImageCms.ImageCmsProfile(io.BytesIO(profile)), ImageCms.createProfile("sRGB"), outputMode="RGB")
    a = np.asarray(im).astype(np.float32); r = np.asarray(Image.open(f"{headless}/{picture}.png").convert("RGB")).astype(np.float32); H, W = r.shape[:2]
    if a.shape[0] < H or a.shape[1] < W: check(False, f"{name}: the picture of the window ({a.shape[1]} x {a.shape[0]}) is smaller than the panel ({W} x {H}): Stage Manager's strip?"); return
    best = min(((np.abs(a[oy:oy + H:9, ox:ox + W:9] - r[::9, ::9]).mean(), oy, ox) for oy in range(a.shape[0] - H + 1) for ox in range(a.shape[1] - W + 1)))
    e = a[best[1]:best[1] + H, best[2]:best[2] + W] - r; k = W / 1600; x, y, w, h = SIGN; key = e[int(y * k):int((y + h) * k) + 1, int(x * k):int((x + w) * k) + 1]
    check(np.abs(key).max() > 64, f"{name}: the SIGN IN key is on the panel"); key[:] = 0   # looked at on its own, left out of the comparison below
    d = e.mean(-1); q = 7; m = np.abs(d[:H // q * q, :W // q * q].reshape(H // q, q, W // q, q).mean((1, 3))); at = np.unravel_index(m.argmax(), m.shape)
    check(m.max() < 20, f"{name}: the panel ({W} x {H}, {best[1]} below the top edge) looks like the headless picture {picture}.png: mean difference {np.abs(d).mean():.2f}, largest over 7 x 7 dots {m.max():.1f} of 255 at ({at[1] * q + 3}, {at[0] * q + 3})")
    s = np.abs(e).max(-1); at = np.unravel_index(s.argmax(), s.shape); check(s.max() < 64, f"{name}: every dot by itself: largest difference {s.max():.0f} of 255 at ({at[1]}, {at[0]}), limit 64")
    x, y, w, h = ICON; box = s[int(y * k):int((y + h) * k) + 1, int(x * k):int((x + w) * k) + 1]; check(box.max() < 16, f"{name}: the icon, every dot by itself: largest difference {box.max():.0f} of 255, limit 16")


def shoot(O, headless):
    bad = 0; T = tempfile.mkdtemp(prefix="seda_window_"); app = f"{T}/SEDA.app"; shutil.copytree(APP, app, symlinks=True); log = open(f"{O}/window.txt", "w")
    say = lambda t: (print(t, flush=True), print(t, file=log, flush=True))

    def check(ok, t):
        nonlocal bad; bad += not ok; say(("PASS " if ok else "FAIL ") + t)
    say(f"{time.strftime('%d %b %Y %H:%M:%S')}, {APP[len(P) + 1:]} of {time.strftime('%d %b %H:%M:%S', time.localtime(os.path.getmtime(APP + '/Contents/MacOS/SEDA')))}")
    for s in usable(): say("usable part of a screen: %d x %d at (%d, %d), %g dots to a point" % (s[2], s[3], s[0], s[1], s[4]))
    front = AppKit.NSWorkspace.sharedWorkspace().frontmostApplication()
    try:
        for name, percent, picture in SHOTS:
            home = f"{T}/{name}"; os.makedirs(f"{home}/Library/Application Support"); store = f"{home}/Library/Application Support/SEDA.settings"
            xml = b'<SEDA stateV="3" editorScalePct="%d"/>' % (percent or 0)
            state = f'<VALUE name="filterState" val="{encode(struct.pack("<II", 0x21324356, len(xml)) + xml + bytes(1))}"/>' if percent else ""
            with open(store, "w") as f:   # two empty device names: JUCE opens no audio device at all
                f.write('<?xml version="1.0" encoding="UTF-8"?>\n<PROPERTIES><VALUE name="audioSetup"><DEVICESETUP deviceType="CoreAudio" audioOutputDeviceName="" audioInputDeviceName=""/></VALUE>' + state + "</PROPERTIES>\n")
            # Opened as a double-click opens it, so it comes to the front. Started as a plain process it may stay behind, and with Stage Manager on (22 Dec 2026) its window is then a tilted thumbnail at the screen's edge.
            subprocess.run(["open", "-n", "--env", f"HOME={home}", "--env", f"CFFIXED_USER_HOME={home}", "--env", "SVL_CONNECT_OFF=1", app, "--args", "-ApplePersistenceIgnoreState", "YES"], check=True, stdin=subprocess.DEVNULL)
            p = None
            try:
                began = time.time(); mine = []
                while time.time() - began < 25 and not mine: time.sleep(0.25); p = program(app) or p; mine = windows(p.processIdentifier()) if p else []
                if not mine: check(False, f"{name}: no window after {time.time() - began:.0f} s ({'the program runs' if program(app) else 'no program'})"); continue
                opened = time.time() - began; time.sleep(2.0); shot = f"{O}/window_{name}.png"
                mine = windows(p.processIdentifier())
                check(len(mine) == 1, f"{name}: {len(mine)} window(s) of the program, the first after {opened:.1f} s")
                b = mine[0]["kCGWindowBounds"]; x, y, w, h = (int(b[k]) for k in ("X", "Y", "Width", "Height"))
                subprocess.run(["screencapture", "-x", "-o", f"-l{int(mine[0]['kCGWindowNumber'])}", shot], check=True, stdin=subprocess.DEVNULL)
                fits = [s for s in usable() if x >= s[0] and y >= s[1] and x + w <= s[0] + s[2] and y + h <= s[1] + s[3]]
                check(bool(fits), f"{name}: window {w} x {h} at ({x}, {y}) lies whole inside the usable part of a screen")
                compare(check, name, shot, picture, headless)
            finally:
                if p and program(app):
                    p.terminate(); end = time.time() + 8   # a normal quit, of this one program
                    while time.time() < end and program(app): time.sleep(0.2)
                    if program(app): p.forceTerminate(); time.sleep(1); say(f"note {name}: did not quit when asked, ended by force")
            saved = re.search(r'name="filterState" val="([^"]+)"', open(store, encoding="utf-8", errors="replace").read())
            kept = decode(saved.group(1))[8:].decode("utf-8", "replace") if saved else ""
            kept_size = re.search(r'editorScalePct="(\d+)"', kept); circuit = re.search(r'id="circuit" value="([\d.]+)"', kept)
            check(bool(kept_size and circuit) and int(kept_size.group(1)) == (percent or 75) and float(circuit.group(1)) == 1.0, f"{name}: after quitting its own settings file holds SIZE {kept_size.group(1) if kept_size else '?'} and CIRCUIT {'2.0' if circuit and float(circuit.group(1)) == 1.0 else '?'}")
        if front: front.activateWithOptions_(0)   # the owner's program back in front
        AppKit.NSRunLoop.currentRunLoop().runUntilDate_(AppKit.NSDate.dateWithTimeIntervalSinceNow_(0.7)); now = AppKit.NSWorkspace.sharedWorkspace().frontmostApplication()
        say(f"front program before: {front.localizedName() if front else '?'}, after: {now.localizedName() if now else '?'}")
    finally:
        shutil.rmtree(T, ignore_errors=True)
    say(f"real_window: {'ALL PASS' if not bad else '%d FAILED' % bad}"); return bool(bad)


if __name__ == "__main__":
    if len(sys.argv) < 2: sys.exit(__doc__)
    if sys.argv[1] == "--again":
        O = os.path.abspath(sys.argv[2]); bad = []; check = lambda ok, text: (bad.append(not ok), print(("PASS " if ok else "FAIL ") + text))
        for name, _, picture in SHOTS: compare(check, name, f"{O}/window_{name}.png", picture, os.path.abspath(sys.argv[3]) if len(sys.argv) > 3 else f"{O}/ui")
        print(f"{len(bad) - sum(bad)} passed, {sum(bad)} failed"); sys.exit(any(bad))
    if sys.argv[1] == "--shoot":
        if idle() < QUIET / 2: print("not quiet any more"); sys.exit(3)
        sys.exit(shoot(sys.argv[2], sys.argv[3]))
    O = os.path.abspath(sys.argv[1]); os.makedirs(O, exist_ok=True); end = time.time() + 60 * float(sys.argv[2] if len(sys.argv) > 2 else 40); headless = os.path.abspath(sys.argv[3]) if len(sys.argv) > 3 else f"{O}/ui"
    while time.time() < end:
        if idle() >= QUIET:
            code = subprocess.run([HEAVY, "--", sys.executable, os.path.abspath(__file__), "--shoot", O, headless], stdin=subprocess.DEVNULL).returncode
            if code != 3: sys.exit(code)
        time.sleep(10)
    print("no quiet moment came: the real window was not looked at"); sys.exit(3)
