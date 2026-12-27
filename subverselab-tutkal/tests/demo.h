#pragma once
/*  ui_snapshot --demo <in.f32, stereo, 44.1 kHz> <out dir> <beat 1 in s>   The sound in which every value moves, made by the plug-in itself: one bar for
    each knob, then all of them together for four bars. Writes demo.f32, SIRA.txt, the screen at the middle of each bar and the whole circuit.   tools/demo_1_1_0.py */
static int demo (const char* inFile, const char* outDir, double beatOne)
{
    const double sr = 44100.0, bpm = 88.5, bar = 240.0 / bpm; const int N = 441;             // 10 ms blocks
    juce::MemoryBlock raw; if (! juce::File (inFile).loadFileAsData (raw)) return 1;
    const auto* x = static_cast<const float*> (raw.getData()); const int total = (int) (raw.getSize() / 8);
    const juce::File dir (outDir); dir.createDirectory();
    struct Move { const char* id; float a, b; };                                              // from a to b and back
    struct Part { const char* name; int bars, voicing; std::vector<Move> moves; std::vector<std::pair<const char*, float>> fixed; };
    const std::vector<Part> parts {
        { "GLUE THRESHOLD", 1, 0, { { "threshold", -10, -34 } }, {} }, { "GLUE RATIO", 1, 0, { { "ratio", 1.5f, 20 } }, {} }, { "SC LOW CUT", 1, 0, { { "scHpf", 0, 300 } }, {} },
        { "ATTACK", 1, 0, { { "attack", 0.1f, 30 } }, { { "threshold", -28 } } }, { "RELEASE", 1, 0, { { "release", 100, 1200 } }, { { "autoRelease", 0 }, { "threshold", -28 } } },
        { "DRIVE", 1, 0, { { "drive", 0, 100 } }, {} }, { "MAKEUP", 1, 0, { { "makeup", 0, 6 } }, { { "autoGain", 0 } } }, { "MIX", 1, 0, { { "mix", 100, 0 } }, { { "threshold", -32 } } },
        { "LA REDUCTION", 1, 1, { { "peakReduction", 0.2f, 0.85f }, { "limit", 0, 1 } }, {} },
        { "PUMP DEPTH", 1, 2, { { "depth", 2, 20 } }, {} }, { "PUMP NOTE", 1, 2, { { "pumpNote", 0, 3 } }, { { "depth", 14 } } }, { "PUMP SHAPE", 1, 2, { { "pumpShape", 0, 2 } }, { { "depth", 14 }, { "pumpNote", 2 } } },
        { "ALL GLUE KNOBS TOGETHER", 4, 0, { { "threshold", -12, -32 }, { "ratio", 2, 14 }, { "scHpf", 0, 220 }, { "attack", 0.3f, 25 }, { "release", 120, 1000 }, { "drive", 0, 70 }, { "makeup", 0, 3 }, { "mix", 100, 45 } }, { { "autoRelease", 0 } } } };
    const std::vector<std::pair<const char*, float>> rest { { "threshold", -20 }, { "ratio", 4 }, { "scHpf", 0 }, { "attack", 10 }, { "release", 300 }, { "autoRelease", 1 }, { "drive", 0 }, { "makeup", 0 }, { "mix", 100 },
        { "autoGain", 1 }, { "peakReduction", 0.5f }, { "limit", 0 }, { "pumpClock", 1 }, { "pumpNote", 2 }, { "pumpShape", 0 }, { "depth", 12 } };

    TutkalAudioProcessor p; Head h; h.bpm = bpm; p.setPlayConfigDetails (2, 2, sr, N); p.setRateAndBufferSizeDetails (sr, N); p.prepareToPlay (sr, N); p.setPlayHead (&h);
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor()); auto& ed = editorOf (e); e->setSize (1280, 503);
    juce::MemoryOutputStream out; juce::String list; juce::MidiBuffer m; double start = beatOne; int now = -1; std::vector<bool> shot (parts.size() * 4, false); double nextTick = 0.0;
    double end = beatOne; for (auto& q : parts) end += q.bars * bar;
    const double tail = juce::jmin (end + 1.5, (double) total / sr);
    for (int b = 0; (b + 1) * N <= (int) (tail * sr); ++b)
    {
        const double t = b * 0.01; int k = now < 0 ? 0 : now;
        while (k + 1 < (int) parts.size() && t >= start + parts[(size_t) k].bars * bar) { start += parts[(size_t) k].bars * bar; ++k; }
        const auto& q = parts[(size_t) k];
        if (k != now)
        {
            now = k; set (p, "voicing", (float) q.voicing); for (auto& [id, v] : rest) set (p, id, v); for (auto& [id, v] : q.fixed) set (p, id, v);
            const int s = (int) start; list << juce::String::formatted ("%d:%02d  %s\n", s / 60, s % 60, q.name);
        }
        const double u = juce::jlimit (0.0, 1.0, (t - start) / (q.bars * bar));
        for (size_t i = 0; i < q.moves.size(); ++i)
        {
            const auto& mv = q.moves[i]; auto* par = p.apvts.getParameter (mv.id); const float a = par->convertTo0to1 (mv.a), z = par->convertTo0to1 (mv.b);
            const double turns = q.bars == 1 ? 1.0 : 1.0 + 0.5 * (double) i;                    // together: each at its own pace
            par->setValueNotifyingHost (a + (z - a) * (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * turns * u)));
        }
        h.ppq = juce::jmax (0.0, (t - beatOne) * bpm / 60.0); h.playing = t >= beatOne;
        juce::AudioBuffer<float> a (2, N); for (int i = 0; i < N; ++i) for (int c = 0; c < 2; ++c) a.setSample (c, i, x[(size_t) ((b * N + i) * 2 + c)]);
        p.processBlock (a, m);
        for (int i = 0; i < N; ++i) for (int c = 0; c < 2; ++c) { const float v = a.getSample (c, i); out.write (&v, 4); }
        if (t >= nextTick) { nextTick += 1.0 / 30.0; ed.face().dialView().setSnapshotClock (t * 1000.0); ed.tickForSnapshot(); }
        for (int f = 0; f < (q.bars > 1 ? 4 : 1); ++f)
            if (const size_t id = (size_t) k * 4 + (size_t) f; ! shot[id] && u > (q.bars > 1 ? 0.15 + 0.2 * f : 0.36))
            {
                shot[id] = true; const auto stem = juce::String (k + 1).paddedLeft ('0', 2) + (q.bars > 1 ? juce::String::charToString ((juce::juce_wchar) ('a' + f)) : juce::String());
                save (ed, dir.getChildFile ("panel_" + stem + ".png")); ed.face().showCircuit (true); save (ed, dir.getChildFile ("sema_" + stem + ".png")); ed.face().showCircuit (false);
            }
    }
    dir.getChildFile ("demo.f32").replaceWithData (out.getData(), out.getDataSize()); dir.getChildFile ("SIRA.txt").replaceWithText (list);
    std::printf ("%s", list.toRawUTF8()); return bad;
}
