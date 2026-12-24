// deckraw <in.f32> <out.f32> <sr> <stopSeconds> <windSpeed> [<seconds>:<key> ...]      keys: stop release ffwd rew play tangle untangle flip unflip half unhalf crinkle uncrinkle
// The deck keys after the KASET engine (2ND DUB, factory settings). Stereo interleaved float32. "engine" as in[0] of the key list = no keys.
#include "../Source/KasetEngine.h"
#include "../Source/KasetDeck.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

int main (int argc, char** argv)
{
    if (argc < 6) return 2;
    std::vector<float> in; float buf[4096]; size_t got;
    FILE* f = std::fopen (argv[1], "rb");
    while ((got = std::fread (buf, 4, 4096, f)) > 0) in.insert (in.end(), buf, buf + got);
    std::fclose (f);
    const int n = (int) in.size() / 2; const double sr = std::atof (argv[3]);
    std::vector<float> l (n), r (n);
    for (int i = 0; i < n; ++i) { l[i] = in[2 * i]; r[i] = in[2 * i + 1]; }

    kaset::Controls c; c.generation = 3; c.wow = c.flutter = c.hiss = 0.5f; c.drive = 0.55f; c.wear = 0.25f;
    static kaset::KasetEngine eng; eng.prepare (sr);
    for (int p = 0; p < n; p += 512) eng.process (&l[p], &r[p], std::min (512, n - p), c);
    const auto l0 = l, r0 = r;

    kaset::DeckFeel feel; feel.stopSeconds = (float) std::atof (argv[4]); feel.windSpeed = (float) std::atof (argv[5]);
    static kaset::Deck deck; deck.prepare (sr, feel);
    std::vector<std::pair<int, std::string>> keys;
    for (int a = 6; a < argc; ++a) { const char* k = std::strchr (argv[a], ':'); keys.push_back ({ (int) (std::atof (argv[a]) * sr), k + 1 }); }
    size_t k = 0; int p = 0; double worst = 0.0; auto was = deck.currentState();
    const char* names[] { "live", "stopping", "stopped", "starting", "joining", "braking", "winding", "tangled", "halving", "rising", "flipping", "crinkled" };
    while (p < n)
    {
        while (k < keys.size() && keys[k].first <= p)
        {
            const auto& s = keys[k++].second;
            if (s == "stop") deck.stopKey (true); else if (s == "release") deck.stopKey (false);
            else if (s == "tangle") deck.tangleKey (true); else if (s == "untangle") deck.tangleKey (false);
            else if (s == "flip") deck.flipKey (true); else if (s == "unflip") deck.flipKey (false);
            else if (s == "half") deck.halfKey (true); else if (s == "unhalf") deck.halfKey (false);
            else if (s == "crinkle") deck.crinkleKey (true); else if (s == "uncrinkle") deck.crinkleKey (false); else if (s == "ffwd") deck.windKey (1); else if (s == "rew") deck.windKey (-1); else deck.playKey();
        }
        const int m = std::min (64, std::min (n - p, k < keys.size() ? std::max (1, keys[k].first - p) : 64));
        const auto t0 = std::chrono::steady_clock::now();
        deck.process (&l[p], &r[p], m);
        worst = std::max (worst, std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count() / (m / sr));
        p += m;
        if (deck.currentState() != was) { was = deck.currentState(); std::printf ("%.3f %s\n", p / sr, names[(int) was]); }
    }
    int diff = 0, last = -1;
    for (int i = 0; i < n; ++i) if (std::memcmp (&l[i], &l0[i], 4) || std::memcmp (&r[i], &r0[i], 4)) { ++diff; last = i; }
    std::printf ("changed %d samples, last at %.3f s; worst block %.1f %% of real time\n", diff, last / sr, worst * 100.0);
    for (int i = 0; i < n; ++i) { in[2 * i] = l[i]; in[2 * i + 1] = r[i]; }
    FILE* o = std::fopen (argv[2], "wb"); std::fwrite (in.data(), 4, in.size(), o); std::fclose (o);
}
