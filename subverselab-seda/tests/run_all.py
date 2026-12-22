#!/usr/bin/env python3
"""SEDA's whole test round on what is in build-connect/, two processes at a time (this Mac has 8 GB).

    ../subverselab-plugin-common/tools/heavy.py -- python3 tests/run_all.py out/round1 [job names ...]

Build first, also through heavy.py:
    cmake --build build-connect -j2 --target plugin_check ui_snapshot signin_check variation_rig wrapper_check session10_released session10_now sedaraw bbd2raw Seda_VST3 Seda_Standalone
The round refuses to start on a program that is older than its sources. Logs land in <folder>/logs, the pictures of the panel in <folder>/ui, the control proof in <folder>/controlproof.
The jobs of ALONE run last, one after the other: they measure time. For CPU numbers to write down, run them again without the low priority:
    ../subverselab-plugin-common/tools/heavy.py --measure -- python3 tests/run_all.py out/round1_cpu rig_ui speed
Exit code 0 only if every job ended with 0 and no line says FAIL or JUCE Assert."""
import concurrent.futures as cf, glob, os, plistlib, re, shutil, subprocess, sys, tempfile, time
P = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
B = f"{P}/build-connect"
VST3 = f"{B}/Seda_artefacts/Release/VST3/SEDA.vst3"
AU10 = os.path.expanduser("~/Library/Audio/Plug-Ins/Components/SEDA.component")   # the 1.0.0 of 19 Oct 2026, as long as nothing newer is installed
PLUGINVAL = f"{P}/../../00_Inbox/lanes_2026-09-29/tools/pluginval/pluginval.app/Contents/MacOS/pluginval"
if len(sys.argv) < 2: sys.exit(__doc__)
O = os.path.abspath(sys.argv[1])
T = tempfile.mkdtemp(prefix="seda_round_")
SOUNDS = f"{P}/out/sounds"
exe = lambda name: f"{B}/{name}_artefacts/Release/{name}"

# which sources each program is made of
PLUGIN = ["Source/*.h", "Source/*.cpp", "Assets/panel_*.jpg", "Assets/*.png", "Assets/Fonts/*.[to]tf"]
MADE_OF = {exe("plugin_check"): PLUGIN + ["tests/plugin_check.cpp", "tests/Svl*.h"], exe("ui_snapshot"): PLUGIN + ["tests/ui_snapshot.cpp"], exe("variation_rig"): PLUGIN + ["tests/variation_rig.cpp"], exe("signin_check"): PLUGIN + ["tests/signin_check.cpp"],
           exe("wrapper_check"): ["tests/wrapper_check.cpp"], exe("session10_now"): PLUGIN + ["tests/session10.cpp"], exe("session10_released"): ["tests/session10.cpp", "tests/released_1.0.0/*.h", "tests/released_1.0.0/*.cpp"],
           f"{B}/sedaraw": ["Source/SedaEngine.h", "Source/Bbd2Engine.h", "tools/sedaraw.cpp", "tools/wavio.h"], f"{B}/bbd2raw": ["Source/Bbd2Engine.h", "tools/bbd2raw.cpp", "tools/wavio.h"],
           f"{VST3}/Contents/MacOS/SEDA": PLUGIN}


def check(circuit, *sections): return [[exe("plugin_check"), "--circuit", circuit, *sections]]


def rig(*groups): return [[exe("variation_rig"), *groups]]


GROUPS = {"sound": ["Circuits", "AgainstRaw", "MonoBusMode", "SampleRates", "ResetAndHostBars"], "loop": ["SelfOscillation", "FeedbackOrder", "Tail", "regrowthInfo"], "perform": ["Perform"], "blocks": ["BlockSizes"],
          "audible": ["Audibility"], "state": ["Parameters", "State", "DryPath", "BypassAndMix0", "Undo"], "panel": ["Editor", "Signature"], "quickproof": ["ControlProof"]}
def proof(name, *options): return [exe("plugin_check"), "--controlproof", "--no-docs", "--out", f"{O}/controlproof/{name}", *options]


# the control proof in parts that run side by side (one piece took 160 s): its sweep, check 1, parameter by parameter in two halves with check 8 (the CPU time of those same calls), and checks 2 to 7. Together the same checks on the same states.
SWEEP = re.findall(r'ParameterID \{ "(\w+)"', open(f"{P}/Source/PluginProcessor.cpp").read())
JOBS = {"proof_sweep_a": [proof(q, "--checks", "1,8", "--param", q) for q in SWEEP[::2]], "proof_sweep_b": [proof(q, "--checks", "1,8", "--param", q) for q in SWEEP[1::2]], "proof_rest": [proof("rest", "--checks", "2,3,4,5,6,7")]}
for g, sections in GROUPS.items():
    for c in ("2.0", "1.0"): JOBS[f"pc{c}_{g}"] = check(c, *sections)
JOBS.update({
    "rig_note": rig("NOTE"), "rig_duck": rig("DUCK"), "rig_prog": rig("PROG"), "rig_state": rig("STATE", "LAT"), "rig_click": rig("CLICK"), "rig_sweep": rig("SWEEP"),
    "ui_pictures": [[exe("ui_snapshot"), f"{O}/ui", "pictures"]], "ui_checks": [[exe("ui_snapshot"), f"{T}/ui", "checks"]],
    "session10": [[exe("session10_released"), f"{T}/s10"], [exe("session10_now"), f"{T}/s10"]],               # a session saved with 1.0.0 = the same samples here
    "session10_au": [[exe("session10_released"), f"{T}/s10au"], [exe("session10_now"), f"{T}/s10au", AU10]],   # the reference = the 1.0.0 installed on this Mac
    "integration": [[sys.executable, f"{P}/tools/integration2.py", SOUNDS]], "measure": [[sys.executable, f"{P}/tools/measure2.py"]], "cut": [[sys.executable, f"{P}/docs/v2_concept/check_cut.py"]],
    "wrapper": [[exe("wrapper_check"), VST3]],
    "signin": [[exe("signin_check"), f"{O}/ui", f"{P}/tests/signin_mock.mjs", f"{P}/../subverselab-fazilsay/Source/Licensing/GrantKey.h"]],   # the licence, against the site's own api/trialGrant.js on this computer
    "pluginval": [[PLUGINVAL, "--strictness-level", "10", "--timeout-ms", "120000", "--validate-in-process", "--skip-gui-tests", "--validate", VST3]],
    "rig_ui": rig("UI"),
    "speed": [[f"{B}/sedaraw", f"{SOUNDS}/vokal.wav", f"{T}/z{c}.wav", "--circuit", c, "--fb", ".6", "--depth", ".5", "--listen", "--stereo", "wide", "--chaos", ".5", "--time-it"] for c in ("1", "2")],
})
ALONE = ["rig_ui", "speed"]


def own_home(name):
    """A home folder for each job: two at a time cannot meet in one cache folder, nothing is written into the owner's Library, no network. The installed AU and the owner's
    Python packages are found only from the real home."""
    if name in ("session10_au", "integration", "measure", "cut"): return {**os.environ, "SVL_CONNECT_OFF": "1"}
    os.makedirs(f"{T}/home_{name}", exist_ok=True)
    return {**os.environ, "HOME": f"{T}/home_{name}", "CFFIXED_USER_HOME": f"{T}/home_{name}", "SVL_CONNECT_OFF": "1"}


def stale():
    old = []
    for program, patterns in MADE_OF.items():
        if not os.path.exists(program): old.append(f"missing: {program[len(P) + 1:]}"); continue
        newest = max((f for p in patterns for f in glob.glob(f"{P}/{p}")), key=os.path.getmtime)
        if os.path.getmtime(newest) > os.path.getmtime(program): old.append(f"{program[len(P) + 1:]} is older than {newest[len(P) + 1:]}")
    return old


def counted(text):
    """passed, failed: the program's own total where it prints one, otherwise its PASS / FAIL lines"""
    if m := re.findall(r"(\d+) passed, (\d+) failed", text): return int(m[-1][0]), int(m[-1][1])
    if m := re.findall(r"variation_rig: (\d+) cases, (\d+) failed", text): return int(m[-1][0]) - int(m[-1][1]), int(m[-1][1])
    if "control proof: summary" in text: text = "\n".join(run[run.rindex("control proof: summary"):] for run in text.split("[controlproof] ") if "control proof: summary" in run)
    if "pluginval" in text and re.search(r"^SUCCESS", text, re.M): return len(re.findall(r"^Completed tests in", text, re.M)), 0
    return len(re.findall(r"^\s*(?:\[check [^\]]*\] |\[)?PASS\b", text, re.M)), len(re.findall(r"^\s*(?:\[check [^\]]*\] |\[)?FAIL\b", text, re.M))


def run(name):
    began = time.time(); code = 0; log = f"{O}/logs/{name}.txt"
    if name == "session10_au":
        try: version = plistlib.load(open(f"{AU10}/Contents/Info.plist", "rb"))["CFBundleShortVersionString"]
        except OSError: version = "none"
        if version != "1.0.0": print(f"{time.strftime('%H:%M:%S')} {name:16s} skipped: the installed SEDA.component is {version}, this job needs 1.0.0", flush=True); return 0, 0, 0, 0
    with open(log, "w") as f:
        for command in JOBS[name]:
            result = subprocess.run(command, cwd=P, stdin=subprocess.DEVNULL, stdout=f, stderr=subprocess.STDOUT, env=own_home(name)).returncode; code = code or result   # the rest still runs after a failure
    text = open(log, errors="replace").read(); passed, failed = counted(text)
    bad = [l[:300] for l in text.splitlines() if re.search(r"FAIL(ED|URE)?\b|JUCE Assert", l) and not re.search(r"\b0 (check line\(s\) )?FAILED|failures? 0\b", l)]
    if name == "speed": print(f"{'':9s}speed (circuit 1.0, then 2.0): " + "; ".join(re.findall(r"realtime_x=\S+", text)), flush=True)
    print(f"{time.strftime('%H:%M:%S')} {name:16s} exit {code}  {passed:4d} passed  {failed} failed  {time.time() - began:5.0f} s", *("   " + b for b in bad[:6]), sep="\n", flush=True)
    return passed, failed, code, len(bad)


names = sys.argv[2:] or list(JOBS)
if unknown := [n for n in names if n not in JOBS]: sys.exit(f"no such job: {', '.join(unknown)}; there are: {', '.join(JOBS)}")
if old := stale(): sys.exit("Not started, build first:\n  " + "\n  ".join(old))
for folder in (f"{O}/logs", f"{O}/ui", f"{O}/controlproof", f"{T}/ui"): os.makedirs(folder, exist_ok=True)
try:
    began = time.time()
    if set(names) & {"integration", "speed"}: subprocess.run([sys.executable, f"{P}/tests/make_sounds.py", SOUNDS], check=True)
    with cf.ThreadPoolExecutor(2) as pool: results = list(pool.map(run, [n for n in names if n not in ALONE]))
    results += [run(n) for n in names if n in ALONE]
finally:
    shutil.rmtree(T, ignore_errors=True)
passed, failed, codes, bad = (sum(r[0] for r in results), sum(r[1] for r in results), sum(r[2] != 0 for r in results), sum(r[3] for r in results))
print(f"ALL: {len(results)} jobs, {passed} passed, {failed} failed, {codes} jobs with a bad exit code, {bad} suspicious lines, {time.time() - began:.0f} s", flush=True)
sys.exit(bool(failed or codes or bad))
