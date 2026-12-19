#include "SenseiCore.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace sensei_plugin
{
const char* const kTypeNames[13] = { "DUSTY", "PUNCHY", "808", "CRISP", "ANALOG", "LIVE", "METALLIC", "HAND DRUM", "8-BIT", "WARM", "HEAVY", "TIGHT", "ROOMY" };

double swingPctToEngine (double p, double dnaSwing)
{
    const double d = juce::jlimit (50.0, 75.0, std::floor (dnaSwing + 0.5));
    if (d > 50 && p <= d) return 0.5 * (p - 50) / (d - 50);
    const double den = 75 - d != 0 ? 75 - d : 25;
    return juce::jlimit (0.0, 1.0, 0.5 + 0.5 * (p - d) / den);
}

double swingEngineToPct (double e, double dnaSwing)
{
    const double d = juce::jlimit (50.0, 75.0, std::floor (dnaSwing + 0.5));
    if (d > 50 && e <= 0.5) return 50 + e * 2.0 * (d - 50);
    const double den = 75 - d != 0 ? 75 - d : 25;
    return juce::jlimit (50.0, 75.0, d + (e - 0.5) * 2.0 * den);
}

int bpmRoll (double tmin, double tmax, double tdef, uint32_t seed)
{
    const double lo = std::floor (tmin + 0.5), hi = std::floor (tmax + 0.5);
    if (hi <= lo) return -1;
    uint32_t s = seed ^ 0x6A09E667u;
    auto rnd = [&s]
    {
        s += 0x6D2B79F5u;
        uint32_t x = s;
        x = (x ^ (x >> 15)) * (x | 1u);
        x ^= x + (x ^ (x >> 7)) * (x | 61u);
        return (double) (x ^ (x >> 14)) / 4294967296.0;
    };
    const double u = rnd(), c = juce::jlimit (lo, hi, tdef), F = (c - lo) / (hi - lo);
    const double x = u < F ? lo + std::sqrt (u * (hi - lo) * (c - lo)) : hi - std::sqrt ((1 - u) * (hi - lo) * (hi - c));
    return (int) juce::jlimit (lo, hi, std::floor (x + 0.5));
}

namespace
{
// TYPE feel nudge (SPEC 13 / D26, proto2/app.js NUDGE): humanize, swing (in %), hat rolls (as complexity) go into the knobs; velocity and ghosts are applied to the engine's result
struct Nudge { double humanize = 0, swing = 0, rolls = 0, vel = 0, ghosts = 0; };
Nudge nudgeFor (const std::string& t)
{
    if (t == "DUSTY") return { 0.10, 3, 0, 0.92, 0 };
    if (t == "PUNCHY") return { 0, 0, 0, 1.08, 0.5 };
    if (t == "LIVE") return { 0.15, 0, 0, 0, 0 };
    if (t == "808") return { 0, 0, 0.05, 0, 0 };
    if (t == "WARM") return { 0.05, 0, 0, 0.95, 0 };
    if (t == "HEAVY") return { 0, 0, 0, 1.10, 0 };
    if (t == "TIGHT") return { -0.10, 0, 0, 0, 0 };
    return {};
}

void fill (sensei::GenerateOptions& o, const Knobs& k, const Nudge& nd, double dnaSwing)
{
    o.density = k.density;
    o.complexity = nd.rolls != 0 ? juce::jlimit (0.0, 1.0, k.complexity + nd.rolls) : k.complexity;
    o.swing = nd.swing != 0 ? swingPctToEngine (juce::jlimit (50.0, 75.0, swingEngineToPct (k.swing, dnaSwing) + nd.swing), dnaSwing) : k.swing;
    o.humanize = nd.humanize != 0 ? juce::jlimit (0.0, 1.0, k.humanize + nd.humanize) : k.humanize;
    o.fill = k.fill; o.energy = k.energy;
}

unsigned voiceMaskOfRows (unsigned rows)
{
    unsigned m = 0;
    for (int r = 0; r < sensei::sound::kRows; ++r)
        if ((rows >> r) & 1u) for (int v : sensei::sound::rowVoices (r)) m |= 1u << v;
    return m;
}
}

sensei::Dna dnaFor (int genre, double stylePos01)
{
    const int gi = juce::jlimit (0, sensei::genreCount() - 1, genre);
    const int n = sensei::genreStyleCount (gi);
    double pos = juce::jlimit (0.0, 1.0, stylePos01) * (double) (n - 1);
    const double near = std::floor (pos + 0.5);
    if (std::abs (pos - near) < 1e-4) pos = near;   // a pure style stays pure whatever the float rounding of the parameter
    return sensei::genreSliderToDna (gi, pos);
}

sensei::Pattern applyEvolve (const sensei::Pattern& prev, const Recipe::Step& step, const sensei::Dna& dna)
{
    sensei::EvolveOptions eo;
    eo.seed = step.seed; eo.amount = step.amount; eo.bar = step.bar; eo.dna = &dna;
    const unsigned lockedVoices = voiceMaskOfRows (step.lockMask);
    for (int v = 0; v < sensei::kNumVoices; ++v) eo.locks[(size_t) v] = ((lockedVoices >> v) & 1u) != 0;
    sensei::Pattern out = sensei::evolve (prev, eo);
    if (lockedVoices != 0)   // locked (and so hand-edited) rows keep exactly the events they had
    {
        std::vector<sensei::Event> ev;
        for (const auto& e : out.events) if (! ((lockedVoices >> e.voice) & 1u)) ev.push_back (e);
        for (const auto& e : prev.events) if ((lockedVoices >> e.voice) & 1u) ev.push_back (e);
        std::stable_sort (ev.begin(), ev.end(), [] (const sensei::Event& a, const sensei::Event& b) { return a.tick < b.tick; });
        out.events = std::move (ev);
    }
    return out;
}

sensei::Pattern buildPattern (const Recipe& r, DnaInfo* info)
{
    const sensei::Dna dna = dnaFor (r.genre, r.stylePos01);
    if (info != nullptr)
    {
        info->swing = dna.swing; info->tempoMin = dna.tempoMin; info->tempoMax = dna.tempoMax; info->tempoDef = dna.tempoDef;
        info->designed = dna.variation.rfind ("designed:", 0) == 0;
    }
    const Nudge nd = nudgeFor (r.typeName);
    const unsigned lockedVoices = r.held != nullptr ? voiceMaskOfRows (r.lockMask) : 0u;

    sensei::GenerateOptions o;
    o.bars = r.bars; o.seed = r.seed; o.bpm = r.hostBpm > 0 ? 0.0 : r.bpm; o.hostBpm = r.hostBpm;
    fill (o, r.steps.empty() ? r.live : r.baseKnobs, nd, dna.swing);
    if (lockedVoices != 0) for (int v = 0; v < sensei::kNumVoices; ++v) if ((lockedVoices >> v) & 1u) o.locks[(size_t) v] = r.held.get();

    // JS gen(): keepLockedVoices (a locked voice the style does not play keeps its hand-made hits) then the TYPE velocity / ghost nudge on the unlocked voices
    auto finish = [&] (sensei::Pattern p, uint32_t seed)
    {
        if (! p.valid) return p;
        if (lockedVoices != 0 && r.held->bars == p.bars && r.held->stepsPerBar == p.stepsPerBar)
        {
            unsigned have = 0;
            for (const auto& e : p.events) have |= 1u << e.voice;
            bool added = false;
            for (int v = 0; v < sensei::kNumVoices; ++v)
                if (((lockedVoices >> v) & 1u) && ! ((have >> v) & 1u))
                    for (const auto& e : r.held->events) if (e.voice == v) { p.events.push_back (e); added = true; }
            if (added) std::stable_sort (p.events.begin(), p.events.end(), [] (const sensei::Event& a, const sensei::Event& b) { return a.tick < b.tick; });
        }
        if (nd.vel != 0 || nd.ghosts != 0)
        {
            std::vector<sensei::Event> ev;
            ev.reserve (p.events.size());
            for (const auto& e : p.events)
            {
                if ((lockedVoices >> e.voice) & 1u) { ev.push_back (e); continue; }
                if (nd.ghosts != 0 && e.kind == 'g'
                    && (sensei::sound::hash32 (std::to_string (seed) + ":" + sensei::kVoiceNames[e.voice] + ":" + std::to_string (e.tick)) & 1u) == 0u)
                    continue;
                auto x = e;
                if (nd.vel != 0) x.velocity = (int) juce::jlimit (1.0, 127.0, std::floor ((double) e.velocity * nd.vel + 0.5));
                ev.push_back (x);
            }
            p.events = std::move (ev);
        }
        return p;
    };

    sensei::Pattern cur = finish (sensei::generate (dna, o), r.seed);
    for (size_t i = 0; i < r.steps.size() && cur.valid; ++i)
    {
        if (r.steps[i].kind == 'e') { cur = applyEvolve (cur, r.steps[i], dna); continue; }
        sensei::GenerateOptions m;
        m.seed = r.steps[i].seed; m.mutateFrom = &cur; m.mutateAmount = r.steps[i].amount;
        m.bpm = o.bpm; m.hostBpm = o.hostBpm;
        m.locks = o.locks;
        fill (m, i + 1 == r.steps.size() ? r.live : r.steps[i].k, nd, dna.swing);
        cur = finish (sensei::generate (dna, m), r.steps[i].seed);
    }
    return cur;
}

std::unique_ptr<Compiled> compile (const sensei::Pattern& p, const sensei::NoteMap& map, const std::string& label, const DnaInfo& dna)
{
    auto c = std::make_unique<Compiled>();
    c->pattern = p;
    c->bars = p.bars;
    c->loopQuarters = (double) p.bars * (double) p.barTicks / (double) sensei::kPPQ;
    c->label = label;
    c->styleName = p.meta.style;
    c->dna = dna;
    c->evs.reserve (p.events.size() * 2);
    for (const auto& e : p.events)
    {
        int note = map.note[(size_t) e.voice];
        if (note < 0) note = sensei::noteMap (sensei::NOTEMAP_GM).note[(size_t) e.voice];
        c->evs.push_back ({ (double) e.tick / sensei::kPPQ, true, note, e.velocity, e.voice });
        c->evs.push_back ({ (double) (e.tick + e.durationTicks) / sensei::kPPQ, false, note, 0, e.voice });
    }
    std::stable_sort (c->evs.begin(), c->evs.end(), [] (const Ev& a, const Ev& b)
    {
        if (a.pos < b.pos) return true;
        if (a.pos > b.pos) return false;
        return a.on < b.on;   // offs first
    });
    return c;
}

BankFiles findBank()
{
    auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    for (auto d = exe.getParentDirectory(); d.exists() && d != d.getParentDirectory(); d = d.getParentDirectory())
    {
        auto k = d.getChildFile ("Resources").getChildFile ("Bank");
        if (k.isDirectory()) return { k.getChildFile ("sensei_bank.txt"), k.getChildFile ("sounds") };
        if (d.getFileName() == "Contents") break;
    }
#ifdef SENSEI_DEV_BANK_FILE
    return { juce::File (SENSEI_DEV_BANK_FILE), juce::File (SENSEI_DEV_SOUND_ROOT) };   // the console check only: the bank in the source tree
#else
    return {};
#endif
}

std::shared_ptr<const sensei::sound::Bank> sharedBank()
{
    static std::mutex m;
    static std::weak_ptr<const sensei::sound::Bank> weak;
    std::lock_guard<std::mutex> l (m);
    if (auto b = weak.lock()) return b;
    const auto f = findBank();
    if (! f.ok()) return nullptr;
    auto bank = std::make_shared<sensei::sound::Bank>();
    std::string err;
    if (! bank->load (f.bankFile.loadFileAsString().toStdString(), &err)) return nullptr;
    weak = bank;
    return bank;
}

namespace
{
struct Cache
{
    std::mutex m;
    std::map<std::string, std::shared_ptr<const SoundData>> map;
};
Cache& cache() { static Cache c; return c; }
}

std::shared_ptr<const SoundData> loadSound (const sensei::sound::Bank& bank, int id)
{
    if (id < 0 || (size_t) id >= bank.sounds().size()) return nullptr;
    const std::string& rel = bank.sounds()[(size_t) id].file;   // "packs/<pack>/<file>.wav", under the bank's sounds folder
    auto& c = cache();
    {
        std::lock_guard<std::mutex> l (c.m);
        auto it = c.map.find (rel);
        if (it != c.map.end()) return it->second;
    }
    const auto f = findBank().soundRoot.getChildFile (juce::String (rel));
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> rd (wav.createReaderFor (f.createInputStream().release(), true));
    if (rd == nullptr || rd->lengthInSamples <= 0 || rd->lengthInSamples > 44100 * 12) return nullptr;
    juce::AudioBuffer<float> b ((int) rd->numChannels, (int) rd->lengthInSamples);
    rd->read (&b, 0, (int) rd->lengthInSamples, 0, true, true);
    auto sd = std::make_shared<SoundData>();
    sd->sampleRate = rd->sampleRate;
    sd->data.resize ((size_t) b.getNumSamples());
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        float m = 0;
        for (int ch = 0; ch < b.getNumChannels(); ++ch) m += b.getSample (ch, i);
        sd->data[(size_t) i] = m / (float) b.getNumChannels();
    }
    std::lock_guard<std::mutex> l (c.m);
    if (c.map.size() > 160)   // drop what no kit holds any more
        for (auto it = c.map.begin(); it != c.map.end();) it = it->second.use_count() == 1 ? c.map.erase (it) : std::next (it);
    c.map[rel] = sd;
    return sd;
}

std::unique_ptr<Kit> buildKit (const sensei::sound::Bank& bank, const std::array<int, sensei::kNumVoices>& ids)
{
    auto k = std::make_unique<Kit>();
    for (int v = 0; v < sensei::kNumVoices; ++v)
    {
        k->id[(size_t) v] = ids[(size_t) v];
        k->gain[(size_t) v] = 0.0f;
        if (ids[(size_t) v] < 0) continue;
        k->s[(size_t) v] = loadSound (bank, ids[(size_t) v]);
        if (k->s[(size_t) v] != nullptr) k->gain[(size_t) v] = (float) std::pow (10.0, bank.gainDb (v, ids[(size_t) v]) / 20.0);
    }
    return k;
}

float velocityGain (int vel)
{
    static const auto table = []
    {
        std::array<float, 128> t {};
        for (int i = 0; i < 128; ++i) t[(size_t) i] = (float) std::pow ((double) i / 127.0, 1.6);
        return t;
    }();
    return table[(size_t) juce::jlimit (0, 127, vel)];
}
}
