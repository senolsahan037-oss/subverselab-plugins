"""JING FANG's sound, preset, score and pitch-bend checks on Windows, four at a time, with their real exit codes.
Run in subverselab-studio after the check tools are built. The same jobs as the Mac's release list (out/*/run_checks.py),
except pluginval (the Mac's own step) and rec_check (a real-time .mp4 for ffprobe, Mac only)."""
import concurrent.futures as cf, glob, os, re, subprocess, sys, time
O = os.path.abspath(sys.argv[1])
os.makedirs(O, exist_ok=True)
root = os.getcwd()
x = lambda n: os.path.abspath(f"build/{n}_artefacts/Release/{n}.exe")
svl = os.path.abspath("build/Release/svl.exe")
pc = lambda *a: [x("plugin_check"), "--root", root, "--svl", svl, "--only", *a]
J = {f"pc1_{k}": pc("1", "--part", f"{k}/4") for k in (1, 2, 3, 4)}
J.update({f"pc{n}": pc(str(n)) for n in (2, 7, 8, 10, 11, 12, 13, 14, 15)})
J.update({"storm": [x("preset_storm")], "score": [x("score_check"), f"{O}/score"], "bend": [x("bend_check"), f"{O}/bend"]})
def run(n):
    t = time.time()
    with open(f"{O}/{n}.txt", "w") as log:
        try:
            p = subprocess.Popen(J[n], cwd=root, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT)
            try: c = p.wait(timeout=900) & 0xFFFFFFFF
            except subprocess.TimeoutExpired:      # standing still: every thread's stack, then end it
                c = "TIMEOUT"
                try:
                    cdb = glob.glob(r"C:\Program Files (x86)\Windows Kits\10\Debuggers\x64\cdb.exe")[0]
                    r = subprocess.run([cdb, "-pv", "-p", str(p.pid), "-lines", "-c", "~*kn 30; q"], stdin=subprocess.DEVNULL, capture_output=True, text=True, errors="replace", timeout=120)
                    stacks = [l[:220] for l in r.stdout.splitlines() if "ModLoad" not in l and l.strip()]
                    log.write("\nSTACKS\n" + "\n".join(stacks) + "\n"); log.flush()
                    print(*(f"STUCK {n}| {l}" for l in stacks), sep="\n", flush=True)
                except Exception as e: print(f"STUCK {n}| no stack: {e}", flush=True)
                p.kill(); p.wait()
        except OSError as e: c = f"NOT STARTED {e}"
    text = open(f"{O}/{n}.txt", errors="replace").read()
    bad = [l[:300] for l in text.splitlines() if re.search(r"FAIL\b|JUCE Assert", l) and not re.search(r"\b0 FAIL", l, re.I)]
    m = re.findall(r"(\d+) (?:checks? )?passed,? (\d+) failed", text)
    print(f"RESULT {n:7s} exit {hex(c) if isinstance(c, int) else c}  {m[-1] if m else '-'}  {len(bad)} bad  {time.time() - t:.0f} s",
          *("   BAD " + b for b in bad[:8]), sep="\n", flush=True)
    return c != 0 or bool(bad)
with cf.ThreadPoolExecutor(4) as p: r = list(p.map(run, J))
print(f"RESULT ALL {len(r)} jobs, {sum(r)} with a problem"); sys.exit(any(r))
