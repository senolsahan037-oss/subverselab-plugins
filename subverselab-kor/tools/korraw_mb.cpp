// korraw_mb: ALEV multiband engine (Source/KorMultiband.h), run exactly as the plug-in runs it.
//   korraw_mb <in.f32> <out.f32> <sampleRate> [key=value ...] [--block N | --blocks random] [--mono] [--bench] [--noprog] [--meters]
//   korraw_mb --latency
//   korraw_mb --stage <in.f32> <out.f32> <sampleRate> drive=<dB>      CONSOLE stage alone, mono, no crossover (C1..C4)
// Interleaved stereo float32 in and out (mono with --mono).
// Keys (1.x): low mid high (heat 0..1), mix (0..1).
// Keys (2.0): type (0 = CONSOLE, 1 = CLASSIC, all bands) or type_low / type_mid / type_high; bmix_<band> (0..1);
//   lvl_<band> (dB); solo_<band>, byp_<band> (0/1); xlo, xhi (Hz); in, out (dB); auto (0/1); dyn (-1..1).
// Defaults are MbParams' (2.0: CONSOLE). A key may glide: name=a:b goes from a to b over the file (a new value at each block).
// --noprog: CONSOLE loudness from the static table alone (calibration). --meters: final vuDb / driveReductionDb per band.
#include "../Source/KorMultiband.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

static std::vector<float> readAll (const char* path)
{
    std::vector<float> v;
    FILE* f = std::fopen (path, "rb");
    if (! f) { std::fprintf (stderr, "cannot open %s\n", path); std::exit (2); }
    float buf[4096]; size_t got;
    while ((got = std::fread (buf, sizeof (float), 4096, f)) > 0) v.insert (v.end(), buf, buf + got);
    std::fclose (f);
    return v;
}
static void writeAll (const char* path, const std::vector<float>& v)
{
    FILE* o = std::fopen (path, "wb");
    if (! o) { std::fprintf (stderr, "cannot write %s\n", path); std::exit (2); }
    std::fwrite (v.data(), sizeof (float), v.size(), o);
    std::fclose (o);
}

static const char* kBandName[3] = { "low", "mid", "high" };

static void assign (kor::MbParams& p, const std::string& k, float v)
{
    if (k == "low") p.low = v; else if (k == "mid") p.mid = v; else if (k == "high") p.high = v; else if (k == "mix") p.mix = v;
    else if (k == "type") for (auto& t : p.type) t = v > 0.5f ? kor::BandType::Classic : kor::BandType::Console;
    else if (k == "xlo") p.xoLowHz = v; else if (k == "xhi") p.xoHighHz = v;
    else if (k == "in") p.inDb = v; else if (k == "out") p.outDb = v;
    else if (k == "auto") p.autoGain = v > 0.5f; else if (k == "dyn") p.dyn = v; else if (k == "glue") p.glue = v;
    else
    {
        for (int b = 0; b < 3; ++b)
        {
            const std::string n = kBandName[b];
            if (k == "type_" + n) { p.type[b] = v > 0.5f ? kor::BandType::Classic : kor::BandType::Console; return; }
            if (k == "bmix_" + n) { p.bmix[b] = v; return; }
            if (k == "lvl_" + n) { p.lvlDb[b] = v; return; }
            if (k == "solo_" + n) { p.solo[b] = v > 0.5f; return; }
            if (k == "byp_" + n) { p.byp[b] = v > 0.5f; return; }
        }
        std::fprintf (stderr, "unknown key %s\n", k.c_str()); std::exit (2);
    }
}

static int stageMain (int argc, char** argv)
{
    if (argc < 5) { std::fprintf (stderr, "usage: korraw_mb --stage in out sr drive=dB\n"); return 2; }
    const double sr = std::atof (argv[4]);
    float driveDb = 0.0f;
    for (int i = 5; i < argc; ++i) if (std::strncmp (argv[i], "drive=", 6) == 0) driveDb = (float) std::atof (argv[i] + 6);
    auto in = readAll (argv[2]);
    const int n = (int) in.size();
    static kor::Console c;
    c.prepare (sr);
    const float d = std::pow (10.0f, driveDb / 20.0f);
    std::vector<float> gp ((size_t) n, std::min (d, 1.0f)), ga ((size_t) n, std::max (d, 1.0f)), out ((size_t) n, 0.0f);
    const float* ip[1] = { in.data() }; float* op[1] = { out.data() };
    c.process (ip, op, 1, n, gp.data(), ga.data());
    // The clean band for post(): the input through the same linear response (an Engine at -60 dB, as the dry path).
    static kor::Engine lin;
    lin.prepare (sr, n, 1);
    kor::Params dp; dp.driveDb = 0.0f; dp.character = kor::Multiband::kCharacter; dp.toneDb = 0.0f; dp.ceilingDb = 0.0f; dp.mix = 1.0f; dp.autoGain = false; dp.in = true;
    lin.setParams (dp);
    std::vector<float> cl ((size_t) n), dummy ((size_t) n, 0.0f);
    for (int i = 0; i < n; ++i) cl[(size_t) i] = in[(size_t) i] * 1.0e-3f;
    float* lp[2] = { cl.data(), dummy.data() };
    lin.process (lp, 2, n);                      // stereo path (the mono path's down-samplers run another delay)
    for (int i = 0; i < n; ++i) out[(size_t) i] = c.post (0, out[(size_t) i], cl[(size_t) i] * 1.0e3f, (double) d);
    writeAll (argv[3], out);
    return 0;
}

int main (int argc, char** argv)
{
    bool bench = false, noprog = false, meters = false;
    for (int i = 1; i < argc; ++i)
        if (std::strcmp (argv[i], "--latency") == 0) { std::printf ("%d\n", kor::Multiband::latencySamples()); return 0; }
        else if (std::strcmp (argv[i], "--stage") == 0) return stageMain (argc, argv);
        else if (std::strcmp (argv[i], "--bench") == 0) bench = true;
        else if (std::strcmp (argv[i], "--noprog") == 0) noprog = true;
        else if (std::strcmp (argv[i], "--meters") == 0) meters = true;
    if (argc < 4) { std::fprintf (stderr, "usage: korraw_mb <in.f32> <out.f32> <sr> [key=value|key=a:b ...] [--block N|--blocks random] [--mono]\n       korraw_mb --latency\n"); return 2; }

    const double sr = std::atof (argv[3]);
    std::vector<std::pair<std::string, std::pair<float, float>>> keys;
    int block = 512; bool randomBlocks = false, mono = false;
    double benchSeconds = 0.0;

    for (int i = 4; i < argc; ++i)
    {
        std::string a (argv[i]);
        if (a == "--bench" || a == "--noprog" || a == "--meters") continue;
        if (a == "--block" && i + 1 < argc) block = std::max (1, std::atoi (argv[++i]));
        else if (a == "--blocks") { randomBlocks = true; ++i; }
        else if (a == "--mono") mono = true;
        else
        {
            const auto eq = a.find ('=');
            if (eq == std::string::npos) { std::fprintf (stderr, "bad argument %s\n", a.c_str()); return 2; }
            const std::string k = a.substr (0, eq), v = a.substr (eq + 1);
            const auto colon = v.find (':');
            const float f0 = (float) std::atof (v.substr (0, colon).c_str());
            const float f1 = (float) std::atof (colon == std::string::npos ? v.c_str() : v.substr (colon + 1).c_str());
            kor::MbParams probe; assign (probe, k, f0);   // validates the key
            keys.push_back ({ k, { f0, f1 } });
        }
    }

    const int ch = mono ? 1 : 2;
    auto in = readAll (argv[1]);
    const int n = (int) (in.size() / (size_t) ch);
    std::vector<float> l ((size_t) n), r ((size_t) n);
    for (int i = 0; i < n; ++i) { l[(size_t) i] = in[(size_t) (ch * i)]; r[(size_t) i] = in[(size_t) (ch * i + ch - 1)]; }

    static kor::Multiband eng;
    eng.progAuto = ! noprog;
    eng.prepare (sr, randomBlocks ? 700 : block, ch);
    uint32_t rng = 0x1234567u;
    for (int p = 0; p < n;)
    {
        int m = block;
        if (randomBlocks) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; m = 1 + (int) (rng % 700u); }
        m = std::min (m, n - p);
        const float t = n > 1 ? (float) p / (float) (n - 1) : 0.0f;
        kor::MbParams q;
        for (const auto& kv : keys) assign (q, kv.first, kv.second.first + (kv.second.second - kv.second.first) * t);
        eng.setParams (q);
        float* io[2] { l.data() + p, r.data() + p };
        const auto t0 = std::chrono::steady_clock::now();
        eng.process (io, ch, m);
        const auto t1 = std::chrono::steady_clock::now();
        if (bench) benchSeconds += std::chrono::duration<double>(t1 - t0).count();
        p += m;
    }

    if (bench) std::fprintf (stderr, "process_seconds %.9f\n", benchSeconds);
    if (meters) for (int b = 0; b < 3; ++b) std::fprintf (stderr, "meter %s vu %.3f dr %.3f\n", kBandName[b], eng.vuDb (b), eng.driveReductionDb (b));
    for (int i = 0; i < n; ++i) { in[(size_t) (ch * i)] = l[(size_t) i]; if (ch == 2) in[(size_t) (2 * i + 1)] = r[(size_t) i]; }
    writeAll (argv[2], in);
    return 0;
}
