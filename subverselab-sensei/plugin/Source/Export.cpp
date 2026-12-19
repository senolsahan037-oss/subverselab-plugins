#include "Export.h"
#include <algorithm>
#include <cmath>

namespace sensei_export
{
long loopSamples (const sensei::Pattern& p, double bpm)
{
    const double quarters = (double) p.bars * (double) p.barTicks / (double) sensei::kPPQ;
    return (long) std::llround (quarters * 60.0 / (bpm > 0 ? bpm : 120.0) * (double) kSampleRate);
}

juce::String safeTag (const juce::String& t)
{
    juce::String o;
    bool dash = false;
    for (auto c : t.toUpperCase())
    {
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        if (ok) { if (dash && o.isNotEmpty()) o << "-"; o << juce::String::charToString (c); dash = false; }
        else dash = true;
    }
    return o;
}

Rendered render (const Job& job, std::atomic<float>* progress, const std::atomic<bool>* cancel)
{
    Rendered out;
    const long S0 = loopSamples (job.pattern, job.bpm);
    out.samples = S0;
    const int nRows = (int) job.rows.size();
    if (S0 <= 0 || nRows == 0) return out;

    std::array<int, sensei::kNumVoices> rowIdx;
    rowIdx.fill (-1);
    for (int i = 0; i < nRows; ++i)
        for (int v = 0; v < sensei::kNumVoices; ++v)
            if ((job.rows[(size_t) i].voiceMask >> v) & 1u) rowIdx[(size_t) v] = i;

    struct Hit { long pos; int voice, vel; };
    std::vector<Hit> hits;
    const double spq = (double) kSampleRate * 60.0 / (job.bpm > 0 ? job.bpm : 120.0);
    for (int pass = 0; pass < 2; ++pass)
        for (const auto& e : job.pattern.events)
        {
            if (rowIdx[(size_t) e.voice] < 0) continue;
            const long pos = (long) pass * S0 + (long) std::ceil ((double) e.tick / (double) sensei::kPPQ * spq - 1e-6);
            hits.push_back ({ pos, e.voice, e.velocity });
        }
    std::stable_sort (hits.begin(), hits.end(), [] (const Hit& a, const Hit& b) { return a.pos < b.pos; });

    std::vector<std::vector<float>> bus ((size_t) nRows, std::vector<float> ((size_t) (2 * S0), 0.0f));
    struct Vox { const sensei_plugin::SoundData* s = nullptr; double pos = 0, step = 0; float gain = 0; bool on = false; long start = 0; };
    std::array<Vox, sensei::kNumVoices> vox {};
    const long total = 2 * S0;
    size_t hi = 0;
    // event-driven: between two hits every active voice is mixed over the stretch
    long pos = 0;
    while (pos < total)
    {
        while (hi < hits.size() && hits[hi].pos <= pos)
        {
            const auto& h = hits[hi++];
            const auto* sd = job.sound[(size_t) h.voice].get();
            if (sd == nullptr || sd->data.empty()) continue;
            if (h.voice == sensei::HAT_CLOSED) vox[sensei::HAT_OPEN].on = false;   // choke
            auto& v = vox[(size_t) h.voice];
            const int row = job.rows.empty() ? 0 : job.rows[(size_t) rowIdx[(size_t) h.voice]].row;
            v.s = sd; v.pos = 0; v.step = sd->sampleRate / (double) kSampleRate;
            v.gain = sensei_plugin::velocityGain (h.vel) * job.gain[(size_t) h.voice] * job.rowLevel[(size_t) row];
            v.on = true;
        }
        const long end = hi < hits.size() ? std::min (total, std::max (pos + 1, hits[hi].pos)) : total;
        for (int vi = 0; vi < sensei::kNumVoices; ++vi)
        {
            auto& v = vox[(size_t) vi];
            if (! v.on) continue;
            auto& b = bus[(size_t) rowIdx[(size_t) vi]];
            const auto& d = v.s->data;
            const double len = (double) d.size();
            for (long i = pos; i < end; ++i)
            {
                if (v.pos >= len - 1) { v.on = false; break; }
                const long i0 = (long) v.pos;
                const float fr = (float) (v.pos - (double) i0);
                b[(size_t) i] += (d[(size_t) i0] + (d[(size_t) i0 + 1] - d[(size_t) i0]) * fr) * v.gain;
                v.pos += v.step;
            }
        }
        pos = end;
        if (progress != nullptr) progress->store (0.9f * (float) pos / (float) total);
        if (cancel != nullptr && cancel->load()) return out;
    }

    out.stems.resize ((size_t) nRows);
    for (int i = 0; i < nRows; ++i) out.stems[(size_t) i].assign (bus[(size_t) i].begin() + S0, bus[(size_t) i].begin() + 2 * S0);
    out.full.assign ((size_t) S0, 0.0f);
    for (const auto& s : out.stems) for (long i = 0; i < S0; ++i) out.full[(size_t) i] += s[(size_t) i];
    float pk = 0.0f;
    for (float x : out.full) pk = std::max (pk, std::abs (x));
    const float g = pk > 0.0f ? kPeak / pk : 1.0f;   // one static gain, up or down, so the full loop peaks at -1 dBFS and the stems keep summing
    if (g != 1.0f)
    {
        for (auto& s : out.stems) for (auto& x : s) x *= g;
        for (auto& x : out.full) x *= g;
    }
    out.gainDb = 20.0 * std::log10 ((double) g);
    out.peakDb = 20.0 * std::log10 (std::max ((double) pk * (double) g, 1e-9));
    return out;
}

juce::MemoryBlock wav24 (const std::vector<float>& x, int sr)
{
    const size_t n = x.size();
    juce::MemoryBlock mb (44 + n * 3);
    auto* d = static_cast<juce::uint8*> (mb.getData());
    auto w32 = [&] (size_t o, juce::uint32 v) { d[o] = (juce::uint8) v; d[o + 1] = (juce::uint8) (v >> 8); d[o + 2] = (juce::uint8) (v >> 16); d[o + 3] = (juce::uint8) (v >> 24); };
    auto w16 = [&] (size_t o, juce::uint32 v) { d[o] = (juce::uint8) v; d[o + 1] = (juce::uint8) (v >> 8); };
    auto tag = [&] (size_t o, const char* s) { for (int i = 0; i < 4; ++i) d[o + (size_t) i] = (juce::uint8) s[i]; };
    tag (0, "RIFF"); w32 (4, (juce::uint32) (36 + n * 3)); tag (8, "WAVE"); tag (12, "fmt "); w32 (16, 16); w16 (20, 1); w16 (22, 1);
    w32 (24, (juce::uint32) sr); w32 (28, (juce::uint32) (sr * 3)); w16 (32, 3); w16 (34, 24); tag (36, "data"); w32 (40, (juce::uint32) (n * 3));
    size_t o = 44;
    for (size_t i = 0; i < n; ++i, o += 3)
    {
        const int v = (int) std::lround (std::max (-1.0f, std::min (1.0f, x[i])) * 8388607.0f);
        d[o] = (juce::uint8) (v & 255); d[o + 1] = (juce::uint8) ((v >> 8) & 255); d[o + 2] = (juce::uint8) ((v >> 16) & 255);
    }
    return mb;
}

juce::MemoryBlock zipOf (const std::vector<std::pair<juce::String, juce::MemoryBlock>>& files)
{
    juce::ZipFile::Builder b;
    const auto now = juce::Time::getCurrentTime();
    for (const auto& f : files) b.addEntry (new juce::MemoryInputStream (f.second.getData(), f.second.getSize(), true), 0, f.first, now);   // 0 = stored
    juce::MemoryBlock out;
    {
        juce::MemoryOutputStream os (out, false);
        b.writeToStream (os, nullptr);
    }
    return out;
}
}
