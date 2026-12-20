#!/usr/bin/env python3
"""Explainer narration (ALEV 2.0 uses EXPLAINER_DIR=demos/explainer_v2_2026-12-05; SEDA/ALEV 1 how-to v2 default), stage 1: narration. One TTS request per part of a chapter (parts are split only at the script's '||N[name]' listening
pauses), channel voice from 09_Yayin/tipografi/KANAL_SESI.json speaking English. The previous part is given as context, the next one is NOT
(v1 leaked the next sentence's first syllable). Clips are never cut. Word times come from the TTS character timestamps.
  python3 tools/video_v2_tts.py c1 c2        (chapters to make; cached by text hash in showcase/video_v2/ses/)
Writes showcase/video_v2/ses/<chapter>.json: parts [{file, dur, pause, anchor, words:[{w, t0, t1, ctl, marks}]}]."""
import os, sys, re, json, hashlib, subprocess, pathlib
HERE = os.path.dirname(os.path.abspath(__file__))
TIPO = os.path.abspath(os.path.join(HERE, "..", "..", "..", "09_Yayin", "tipografi"))
V = os.environ.get("EXPLAINER_DIR") or os.path.join(HERE, "..", "showcase", "video_v2"); SES = os.path.join(V, "ses"); os.makedirs(SES, exist_ok=True)
for l in open(os.path.expanduser("~/Desktop/YoutubeFaceless/ConfessionPub/legacy/Tools/.env.fal")):
    if l.startswith("FAL_KEY="): os.environ["FAL_KEY"] = l.split("=", 1)[1].strip()
sys.path.insert(0, TIPO); import ses as S
voice = json.load(open(os.path.join(TIPO, "KANAL_SESI.json"))); voice["language_code"] = "en"   # the channel voice; only the spoken language changes

def parse(text):
    """-> parts: [{say, pause, anchor, toks:[{w, ctl, marks}]}]. {ctl} / [mark] attach to the next word; '||N[name]' ends a part."""
    parts, cur, pend_ctl, pend_marks = [], [], None, []
    for tok in text.split():
        m = re.fullmatch(r"\|\|([0-9.]+)\[(\w+)\](.*)", tok)
        if m:
            parts.append({"toks": cur, "pause": float(m.group(1)), "anchor": m.group(2)}); cur = []; tok = m.group(3)
            if not tok: continue
        while True:
            m = re.match(r"^\{(\w+)\}|^\[(\w+)\]", tok)
            if not m: break
            if m.group(1): pend_ctl = m.group(1)
            else: pend_marks.append(m.group(2))
            tok = tok[m.end():]
        if not tok: continue
        cur.append({"w": tok, "ctl": pend_ctl, "marks": pend_marks}); pend_ctl, pend_marks = None, []
    if cur: parts.append({"toks": cur, "pause": 0.0, "anchor": None})
    for p in parts: p["say"] = " ".join(t["w"] for t in p["toks"])
    return parts

def main(ids):
    sc = json.load(open(os.path.join(V, "script.json"))); ch = {c["id"]: c for c in sc["chapters"]}
    for cid in ids:
        parts = parse(ch[cid]["text"]); out = []; prev = ""
        for k, p in enumerate(parts):
            h = hashlib.sha1((voice["ad"] + "|en|" + prev[-300:] + "|" + p["say"]).encode()).hexdigest()[:10]
            wav = os.path.join(SES, f"{cid}_{k}_{h}.wav"); wj = wav[:-4] + ".words.json"
            if not os.path.exists(wav):
                data, words = S._fal_tts(p["say"], prev[-300:], "", voice); mp3 = wav[:-4] + ".mp3"; open(mp3, "wb").write(data)
                subprocess.run(["ffmpeg", "-y", "-v", "error", "-i", mp3, "-ar", "48000", "-ac", "1", wav], check=True); os.remove(mp3)
                json.dump(words, open(wj, "w"), ensure_ascii=False)
            words = json.load(open(wj)); dur = S._sure(pathlib.Path(wav))
            if len(words) != len(p["toks"]): sys.exit(f"{cid} part {k}: {len(words)} spoken words vs {len(p['toks'])} script words")
            ws = [{"w": t["w"], "t0": round(w["bas"], 3), "t1": round(w["son"], 3), "ctl": t["ctl"], "marks": t["marks"]} for t, w in zip(p["toks"], words)]
            out.append({"file": os.path.basename(wav), "dur": round(dur, 3), "pause": p["pause"], "anchor": p["anchor"], "words": ws})
            print(f"{cid}_{k}: {dur:5.2f} s, {len(ws)} words, then pause {p['pause']} s [{p['anchor']}]", flush=True)
            prev = (prev + " " + p["say"]).strip()
        json.dump({"id": cid, "parts": out}, open(os.path.join(SES, f"{cid}.json"), "w"), indent=1)

if __name__ == "__main__":
    main(sys.argv[1:] or [c["id"] for c in json.load(open(os.path.join(V, "script.json")))["chapters"]])
