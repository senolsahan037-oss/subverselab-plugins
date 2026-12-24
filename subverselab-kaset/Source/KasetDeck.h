#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

/*  The deck keys: STOP, REW, F.FWD, PLAY (owner, 23 Dec 2026), TANGLE, FLIP, HALF and CRINKLE (owner, 24 Dec 2026).

    STOP   momentary: held, the tape slows to a stand; released, it spins up again and carries on.
    F.FWD  latches: winds forward through what was just played until it catches up with the present, then plays on.
    REW    latches: winds back through what was just played until the kept tape runs out, then plays on.
    PLAY   ends winding.
    TANGLE momentary: held, the loose tape takes hold of the capstan (docs/ARASTIRMA_bant_dolanmasi.md). It then winds unevenly onto the
           shaft, pours out past it, or throws the pile off and starts again from a single turn, in no fixed order, while the take-up
           side comes back in uneven jerks. Released, the tape is freed and spins up into the present.
    FLIP   momentary: auto-reverse. The pinch roller lets go, the head turns over, the tape runs the other way (what was just played,
           backwards) with the head's azimuth still settling. Released, or when the kept tape runs out, it turns back into the present.
    HALF   momentary: the motor drops to half speed. Released, it glides back up and joins the present.
    CRINKLE momentary: a crumpled stretch of tape crosses the head: creases lift it off for a few ms, the speed trembles, the tracks
           skew. Released, smooth tape again.
    FLIP, HALF and CRINKLE act on a press and a release only: a key still held after STOP or after the tape ran out does nothing more.
    Sounds set by ear on the trial tools/deneme_tuslar/tuslar.py; the owner chose all three after listening.

    An effect hears its input live, so there is no future to wind into. The deck keeps the last seconds of its own output
    (`keepSeconds`) and moves a second read head over them; every road ends at the live signal.

    While the tape simply plays, process() hands the input through untouched, bit for bit, with no latency.
    Goes after the auto gain: before it, the silence of a stopped tape would be answered with more gain.
    Plain C++, no JUCE. process() allocates nothing. */
namespace kaset
{
struct DeckFeel
{
    float stopSeconds = 0.8f;     // full speed to a stand (owner, 23 Dec 2026: "stop ağır olsun")
    float startSeconds = 0.16f;   // a stand to full speed
    float windSpeed = 14.0f;      // times normal speed
    float windLevel = 0.32f;      // the head only brushes the tape while it winds
    float keepSeconds = 30.0f;
    // TANGLE, set by ear after the owner's notes, not measured on a machine.
    float catchSeconds = 0.6f;      // from the grab until the motor has hauled itself back
    float catchDrag = 0.4f;         // speed at the worst of the grab
    float turnsPerSecond = 7.6f;    // 47.6 mm/s round a 2 mm shaft
    float layerGain = 0.03f;        // speed gained by each turn lying on the shaft
    float climb = 0.5f;             // how far the tape rides off its track at the head
    float pulledLevel = 0.95f;      // the take-up side, dragged back onto the shaft: how loud it comes through
    float pileWow = 0.18f;          // the slow swing of the rubber roller over the pile
    float givesUpSeconds = 24.0f;   // then the motor gives up
};

class Deck
{
public:
    enum class State { live, stopping, stopped, starting, joining, braking, winding, tangled, halving, rising, flipping, crinkled };

    void prepare (double sampleRate, const DeckFeel& f = {})
    {
        sr = (float) sampleRate;
        feel = f;
        size = (int64_t) (feel.keepSeconds * sr) + 4096;
        for (auto& l : line) l.assign ((size_t) size, 0.0f);
        // Windowed sinc, kZero zero crossings each side, kRes points between two of them.
        kernel.resize ((size_t) (kZero * kRes) + 2, 0.0f);
        for (int i = 0; i <= kZero * kRes; ++i)
        {
            const double t = (double) i / kRes, u = t / kZero;
            const double s = i == 0 ? 1.0 : std::sin (kPiD * t) / (kPiD * t);
            kernel[(size_t) i] = (float) (s * (0.42 + 0.5 * std::cos (kPiD * u) + 0.08 * std::cos (2.0 * kPiD * u)));
        }
        reset();
    }

    void reset()
    {
        for (auto& l : line) std::fill (l.begin(), l.end(), 0.0f);
        written = 0; pos = 0.0; speed = 1.0f; state = State::live;
        stopHeld = false; wind = 0; blend = 0.0f; wobble = 0.0f; rng = 22222u;
        tangle = {}; caughtMix = 0.0f;
        flipHeld = halfHeld = crinkleHeld = false;
        fxTime = fxMix = skew = skewTarget = loss = lossTarget = 0.0f; cut = cutTarget = 20000.0f;
        for (int ch = 0; ch < 2; ++ch) f1[ch] = f2[ch] = 0.0f;
        for (int ch = 0; ch < 2; ++ch) lp1[ch] = lp2[ch] = hp[ch] = 0.0f;
    }

    // Keys. Call from the audio thread, before the block they belong to.
    void stopKey (bool held)
    {
        if (held == stopHeld) return;
        stopHeld = held;
        if (held) { leaveLive(); wind = 0; state = State::stopping; }
        else if (state == State::stopping || state == State::stopped) state = State::starting, begin = true;
    }
    /** Held: the loose tape takes hold of the capstan, and what happens then is different every time. Released: it is freed. */
    void tangleKey (bool held)
    {
        if (stopHeld) return;
        if (held && state != State::tangled) catchTape();
        else if (! held && state == State::tangled) state = State::braking;
    }
    /** Held: auto-reverse, the tape runs the other way. Released: it turns back over and spins up into the present. */
    void flipKey (bool held)
    {
        if (held == flipHeld) return;
        flipHeld = held;
        if (stopHeld || state == State::tangled || wind != 0) return;
        if (held && state != State::flipping) { leaveLive(); state = State::flipping; startKeySound(); }
        else if (! held && state == State::flipping) state = State::braking;
    }
    /** Held: half speed. Released: the motor glides back up and the tape joins the present. */
    void halfKey (bool held)
    {
        if (held == halfHeld) return;
        halfHeld = held;
        if (stopHeld || state == State::tangled || wind != 0) return;
        if (held && state != State::halving) { leaveLive(); state = State::halving; startKeySound(); }
        else if (! held && state == State::halving) state = State::rising;
    }
    /** Held: a crumpled stretch of tape crosses the head. Released: smooth tape again. */
    void crinkleKey (bool held)
    {
        if (held == crinkleHeld) return;
        crinkleHeld = held;
        if (stopHeld || state == State::tangled || wind != 0) return;
        if (held && state != State::crinkled) { leaveLive(); state = State::crinkled; startKeySound(); }
        else if (! held && state == State::crinkled) state = State::rising;
    }
    void windKey (int direction)      // +1 F.FWD, -1 REW
    {
        if (stopHeld || state == State::tangled || wind == direction) return;     // a caught tape cannot wind
        leaveLive();
        wind = direction;
        state = State::braking;
    }
    void playKey()
    {
        if (stopHeld || wind == 0) return;
        wind = 0;
        state = State::braking;
    }

    // For the panel: the reels turn at reelSpeed(), signed; the key of the present state is down.
    State currentState() const { return state; }
    int winding() const { return wind; }
    float reelSpeed() const { return state == State::live || state == State::joining ? 1.0f : speed; }

    /** In place, stereo. */
    void process (float* L, float* R, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const size_t w = (size_t) (written % size);
            line[0][w] = L[i];
            line[1][w] = R[i];
            ++written;
            if (state == State::live)
                continue;                       // untouched
            advance();

            float out[2];
            const float a = std::abs (speed);
            // A playback head gives less the slower the tape passes; past normal speed the winding level takes over.
            // The last tenth of the speed also fades: at the stand the output is a held level, and cutting that off would click.
            const float last = std::min (1.0f, a * 10.0f);
            const float g = a <= 1.0f ? std::pow (a, state == State::halving || state == State::rising ? 0.35f : 0.7f) * last * last * levelNow : levelNow;
            for (int ch = 0; ch < 2; ++ch)
                out[ch] = a < 1.0e-4f ? 0.0f : read (line[ch], pos - (ch == 1 ? (double) skew : 0.0), a) * g;
            if (caughtMix > 0.0f)
                caught (out);
            if (fxMix > 0.0f)
                worn (out);
            if (windColour > 1.0e-4f)
                colour (out);

            // Between the second head and the live signal. After a start the head trails by about 80 ms: different moments of the music,
            // equal power. Everywhere else both play the same moment: a straight blend, or the join would bulge by 3 dB.
            const float s = trailing ? std::sin (0.5f * kPiF * blend) : blend, c = trailing ? std::cos (0.5f * kPiF * blend) : 1.0f - blend;
            L[i] = L[i] * s + out[0] * c;
            R[i] = R[i] * s + out[1] * c;
            if (state == State::joining && blend >= 1.0f)
                state = State::live;
        }
    }

private:
    static constexpr int kZero = 8, kRes = 512;
    static constexpr double kPiD = 3.14159265358979323846;
    static constexpr float kPiF = 3.14159265f;
    static constexpr float kNear = (float) kZero + 1.0f;   // closest the second head may come to the present at normal speed

    // Everything a caught tape remembers; made new at every catch.
    struct Tangle
    {
        enum class Act { winding, spilling, throwing };
        Act act = Act::winding;
        float time = 0.0f, actEnd = 0.0f;                   // seconds since the catch, and when the present act ends
        float turns = 0.0f, pile = 0.0f;                    // of the shaft since the catch; lying on it now
        int turnNo = -1;
        float motor = 1.0f, lump = 1.0f, rough = 0.0f, walk = 0.0f, climbed = 0.0f, loose = 0.0f, lift = 0.0f, wowPhase = 0.0f;
        float thumpTime = 10.0f, thumpDepth = 0.0f;         // a fold landing on the pile
        float tugTime = 10.0f, tugLength = 0.3f, tugDepth = 0.0f, nextTug = 1.1f, pull = 0.06f;   // the take-up side
        float backLevel = 0.0f, backFade = 0.0f;
        double start = 0.0, back = 0.0, backOld = 0.0, backFrom = 0.0;                            // its read head
        float j1[2] {}, j2[2] {};
        unsigned dice = 1u;
    };

    void catchTape()
    {
        leaveLive();
        wind = 0;
        state = State::tangled;
        tangle = {};
        // Seeded by where on the tape it was caught: every catch takes its own course.
        tangle.dice = rng ^ ((unsigned) written * 2654435761u);
        tangle.actEnd = 1.8f + 1.0f * roll();
        tangle.start = tangle.back = tangle.backOld = tangle.backFrom = pos;
    }

    float roll() { tangle.dice = tangle.dice * 1664525u + 1013904223u; return (float) (tangle.dice >> 8) * (1.0f / 16777216.0f); }
    static float smooth (float u) { u = std::clamp (u, 0.0f, 1.0f); return u * u * (3.0f - 2.0f * u); }

    void leaveLive()
    {
        if (state != State::live && state != State::joining) return;
        if (state == State::live)
        {
            pos = (double) written - kNear;
            speed = 1.0f;
            blend = 1.0f;
            trailing = false;
            levelNow = 1.0f;
            windColour = 0.0f;
        }
    }

    float noise() { rng = rng * 1664525u + 1013904223u; return (float) (int) rng * (1.0f / 2147483648.0f); }

    void advance()
    {
        const float dt = 1.0f / sr;
        if (state == State::joining)      blend = std::min (1.0f, blend + dt / 0.045f);
        else                              blend = std::max (0.0f, blend - dt / 0.006f);

        switch (state)
        {
            case State::live: case State::stopped: break;

            case State::stopping:
                slow (feel.stopSeconds);
                if (std::abs (speed) < 0.012f) { speed = 0.0f; state = State::stopped; }
                break;

            case State::braking:          // reels to a stand before they turn the other way or wind
                slow (std::abs (speed) > 1.5f ? 0.20f : 0.13f);
                if (std::abs (speed) < 0.02f)
                {
                    speed = 0.0f;
                    if (wind == 0) { state = State::starting; begin = true; }
                    else
                    {
                        state = State::winding;
                        // Forward: from the oldest tape still kept towards the present. Back: from where the tape stands.
                        if (wind > 0) pos = (double) oldest();
                    }
                }
                break;

            case State::winding:
            {
                wobble += (noise() - wobble) * std::min (1.0f, 2.0f * kPiF * 9.0f * dt);
                const float full = feel.windSpeed * (1.0f + 1.6f * wobble);
                float target = full * (float) wind;
                if (wind > 0)
                {
                    // The last stretch: the wind runs down into normal speed exactly as it reaches the present.
                    const float behind = (float) ((double) written - kNear - pos) * dt;
                    target = std::min (target, 1.0f + kLand * std::max (0.0f, behind));
                    if (target < speed) speed = target;
                    if (behind * sr < 2.5f && speed < 1.05f) { wind = 0; state = State::joining; trailing = false; }
                }
                else if (pos < (double) oldest() + 0.12 * feel.windSpeed * sr)
                {
                    wind = 0; state = State::braking;      // the tape has run out
                    break;
                }
                speed += (target - speed) * std::min (1.0f, dt / 0.11f);
                break;
            }

            case State::starting:
                if (begin) { begin = false; speed = 0.0f; ramp = 0.0f; pos = (double) written - kNear; levelNow = 1.0f; windColour = 0.0f; }
                ramp = std::min (1.0f, ramp + dt / feel.startSeconds);
                speed = ramp * ramp * (3.0f - 2.0f * ramp);
                if (ramp >= 1.0f) { state = State::joining; trailing = true; }
                break;

            case State::joining:
                speed += (1.0f - speed) * std::min (1.0f, dt / 0.01f);
                break;

            case State::halving:
            {
                fxTime += dt;
                wobble += (noise() - wobble) * std::min (1.0f, 2.0f * kPiF * 6.0f * dt);
                // A slow motor runs less evenly: a little wow and drift on top of the half.
                const float target = 0.5f * (1.0f + 0.006f * std::sin (2.0f * kPiF * 0.55f * fxTime) + 0.25f * wobble);
                speed += (target - speed) * std::min (1.0f, dt / 0.09f);
                break;
            }

            case State::rising:
                speed += (1.0f - speed) * std::min (1.0f, dt / 0.06f);
                if (std::abs (1.0f - speed) < 0.004f) { speed = 1.0f; state = State::joining; trailing = true; }
                break;

            case State::flipping:
            {
                fxTime += dt;
                const float t = fxTime, turn = 0.24f;
                if (t < 0.09f) speed = 1.0f - smooth (t / 0.09f);       // the pinch roller lets go
                else if (t < turn) speed = 0.0f;                         // the head turns over
                else
                {
                    const float s = t - turn;
                    wobble += (noise() - wobble) * std::min (1.0f, 2.0f * kPiF * 5.0f * dt);
                    speed = -(smooth (s / 0.14f) * (1.0f + 0.05f * std::exp (-3.0f * s) * std::sin (2.0f * kPiF * 2.2f * s))
                              + 0.004f * std::sin (2.0f * kPiF * 0.8f * t) + 0.15f * wobble);
                }
                // The turned head never sits quite where it did: the tracks skew, the treble settles in, never all the way.
                const float s = std::max (0.0f, t - turn);
                skewTarget = sr * (0.00008f + 0.0003f * std::exp (-s / 0.25f) * (0.5f + 0.5f * std::cos (2.0f * kPiF * 3.0f * s)));
                cutTarget = t < turn ? 2500.0f : 9000.0f - 6000.0f * std::exp (-s / 0.3f);
                lossTarget = t < turn ? 0.6f : 0.15f * std::exp (-s / 0.2f);
                if (pos < (double) oldest() + 0.25 * sr) state = State::braking;      // the kept tape has run out: turn back
                break;
            }

            case State::crinkled:
            {
                fxTime += dt;
                if (fxTime >= nextCrease)
                {
                    const bool bunch = keyRoll() < 0.2f;              // creases come in clusters where the tape was folded
                    creaseTime = 0.0f;
                    creaseLength = 0.012f + 0.05f * keyRoll();
                    creaseDepth = 0.35f + 0.6f * keyRoll();
                    creaseKick = (keyRoll() - 0.5f) * 0.07f;
                    nextCrease = fxTime + (bunch ? 0.03f + 0.05f * keyRoll() : 0.06f + 0.22f * keyRoll());
                }
                creaseTime += dt;
                const float env = creaseTime < creaseLength ? std::sin (kPiF * creaseTime / creaseLength) : 0.0f;
                wobble += (noise() - wobble) * std::min (1.0f, 2.0f * kPiF * 22.0f * dt);
                walkFx += (noise() - walkFx) * std::min (1.0f, 2.0f * kPiF * 1.5f * dt);
                const float target = 0.985f * (1.0f + 0.8f * wobble + creaseKick * env);
                speed += (target - speed) * std::min (1.0f, dt / 0.004f);
                lossTarget = creaseDepth * env;
                skewTarget = sr * 0.00025f * std::clamp (0.5f + 50.0f * walkFx + 0.6f * env, 0.0f, 1.0f);
                cutTarget = std::clamp (7500.0f * std::pow (0.2f, lossTarget) * (0.9f + 30.0f * walkFx), 900.0f, 12000.0f);
                break;
            }

            case State::tangled:
                flail (dt);
                break;
        }

        caughtMix += ((state == State::tangled ? 1.0f : 0.0f) - caughtMix) * std::min (1.0f, dt / 0.012f);
        if (caughtMix < 1.0e-4f) caughtMix = 0.0f;
        if (caughtMix > 0.0f) pullBack (dt);
        if (state != State::tangled) tangle.lift -= tangle.lift * std::min (1.0f, dt / 0.03f);

        // FLIP and CRINKLE at the head: the tracks skew, the treble and the level come and go.
        {
            const bool on = state == State::flipping || state == State::crinkled;
            fxMix += ((on ? 1.0f : 0.0f) - fxMix) * std::min (1.0f, dt / 0.02f);
            if (fxMix < 1.0e-4f) fxMix = 0.0f;
            if (! on) { skewTarget = 0.0f; lossTarget = 0.0f; cutTarget = 0.45f * sr; }
            skew += (skewTarget - skew) * std::min (1.0f, dt / 0.01f);
            if (! on && skew < 1.0e-3f) skew = 0.0f;
            loss += (lossTarget - loss) * std::min (1.0f, dt / (lossTarget > loss ? 0.003f : 0.012f));
            cut += (cutTarget - cut) * std::min (1.0f, dt / 0.01f);
        }

        // Sound of the wind: quieter and thinner the faster the tape passes, back to plain playing at normal speed.
        const float over = state == State::tangled ? 0.0f : std::clamp ((std::abs (speed) - 1.0f) / 3.0f, 0.0f, 1.0f);
        const float brush = 1.0f + 0.9f * wobble * over;
        levelNow += ((1.0f + (feel.windLevel * brush - 1.0f) * over) - levelNow) * std::min (1.0f, dt / 0.004f);
        windColour += (over - windColour) * std::min (1.0f, dt / 0.004f);

        pos = std::clamp (pos + (double) speed, (double) oldest(), (double) written - kNear);
    }

    /** One sample of the caught tape: what the shaft, the motor and the slack do. */
    void flail (float dt)
    {
        using Act = Tangle::Act;
        Tangle& t = tangle;
        t.time += dt;
        // Nobody can say what a caught tape does next: it winds, it pours out past the shaft, or the pile flies off and a single turn
        // starts all over.
        if (t.time >= t.actEnd)
        {
            const float r = roll();
            t.act = t.act == Act::winding ? (r < 0.6f ? Act::throwing : Act::spilling)
                  : t.act == Act::spilling ? (r < 0.65f ? Act::throwing : Act::winding) : Act::winding;
            if (t.act == Act::throwing) t.pile = 1.0f;
            t.actEnd = t.time + (t.act == Act::winding ? 0.8f + 2.4f * roll() : t.act == Act::spilling ? 0.6f + 1.3f * roll() : 0.14f + 0.18f * roll());
        }
        if ((int) t.turns != t.turnNo)
        {
            t.turnNo = (int) t.turns;
            t.lump = 0.4f + 1.2f * roll();
            if (t.act == Act::winding)
            {
                const float r = roll();
                if (r < 0.14f) t.pile -= 1.0f;                                                              // a turn slips off
                else if (r < 0.34f) { t.pile += 3.0f; t.thumpTime = 0.0f; t.thumpDepth = 0.5f + roll(); }   // a fold lands on it
                else t.pile += 1.0f;
            }
        }
        if (t.act == Act::spilling) t.pile -= 2.0f * dt;
        t.pile = std::clamp (t.pile, 0.0f, 30.0f);
        t.loose += ((t.act == Act::spilling ? 1.0f : 0.0f) - t.loose) * std::min (1.0f, dt / 0.05f);

        // The motor: dragged by the grab, loaded by the pile, jolted almost to a stand when the pile is torn off.
        const float load = smooth ((t.pile - 6.0f) / 16.0f);
        const float want = t.act == Act::throwing ? 0.1f : t.act == Act::spilling ? 0.93f : 0.96f - 0.36f * load;
        t.motor += (want - t.motor) * std::min (1.0f, dt / (t.act == Act::throwing ? 0.035f : 0.16f));
        const float grabbed = 1.0f - (1.0f - feel.catchDrag) * std::sin (kPiF * std::sqrt (std::min (1.0f, t.time / feel.catchSeconds)));
        const float motor = t.motor * grabbed * (1.0f - smooth ((t.time - feel.givesUpSeconds) / 6.0f));
        t.turns += dt * feel.turnsPerSecond * motor;

        // What the pile does to the speed: thicker is faster, a crease knocks the rubber roller, slack tape trembles.
        const float fat = 1.0f + feel.layerGain * std::min (t.pile, 14.0f) * (1.0f - 0.7f * t.loose);     // slack tape slips over the pile
        const float uneven = t.lump * std::min (1.0f, t.pile / 8.0f);
        const float d = (t.turns - std::floor (t.turns) - 0.6f) / 0.07f;
        const float fold = std::exp (-d * d);
        t.rough += (noise() - t.rough) * std::min (1.0f, 2.0f * kPiF * 14.0f * dt);
        t.wowPhase += dt * 1.5f * std::max (0.25f, speed);
        t.wowPhase -= std::floor (t.wowPhase);
        const float swing = 1.0f + feel.pileWow * smooth ((t.pile - 3.0f) / 14.0f)
                                       * (std::sin (2.0f * kPiF * t.wowPhase) + 0.35f * std::sin (4.0f * kPiF * t.wowPhase + 1.0f));
        t.thumpTime += dt;
        const float thump = t.thumpTime < 0.09f ? t.thumpDepth * std::sin (kPiF * t.thumpTime / 0.09f) : 0.0f;

        // The take-up side does not come in step: its reel holds, then gives in a jerk, never twice the same.
        if (t.time >= t.nextTug)
        {
            t.tugTime = 0.0f;
            t.tugLength = 0.14f + 0.56f * roll();
            t.tugDepth = 0.6f + 1.1f * roll();
            const float a = roll(), b = roll();
            t.nextTug = t.time + t.tugLength + 0.08f + 0.88f * a * b;
        }
        t.tugTime += dt;
        const float env = t.act == Act::winding && t.tugTime < t.tugLength
                              ? std::sqrt (std::max (0.0f, std::sin (kPiF * t.tugTime / t.tugLength))) : 0.0f;
        const float wantPull = 0.06f + t.tugDepth * env;
        t.pull += (wantPull - t.pull) * std::min (1.0f, dt / (wantPull > t.pull ? 0.012f : 0.045f));

        const float target = std::max (0.0f, motor * fat * swing * (1.0f - 0.3f * thump) * (1.0f - 0.2f * env)
                                             * (1.0f + 0.09f * uneven * std::sin (2.0f * kPiF * t.turns))
                                             * (1.0f - 0.22f * uneven * fold) * (1.0f + (1.2f + 4.0f * t.loose) * t.rough));
        speed += (target - speed) * std::min (1.0f, dt / 0.006f);

        // At the head: the tape rides up and down the shaft, hangs slack while it pours out, and leaves the head at a bump.
        const float up = feel.climb * smooth ((t.pile - 1.0f) / 12.0f) + 0.3f * t.loose;
        t.walk += (noise() - t.walk) * std::min (1.0f, 2.0f * kPiF * 3.0f * dt);
        t.climbed = std::clamp (up * (0.75f + 0.22f * std::sin (2.0f * kPiF * t.turns + 1.3f)
                                      + 0.35f * std::sin (2.0f * kPiF * 0.21f * t.time) + 15.0f * t.walk), 0.0f, 1.0f);
        float jump = std::max (0.8f * std::min (1.0f, t.pile / 20.0f) * t.lump * fold, 0.6f * thump);
        jump = std::max (jump, t.loose * std::clamp (30.0f * t.rough, 0.0f, 0.8f));
        jump = t.act == Act::throwing ? 1.0f : std::min (1.0f, jump);
        t.lift += (jump - t.lift) * std::min (1.0f, dt / (jump > t.lift ? 0.004f : 0.03f));
    }

    /** The read head of the take-up side, dragged back onto the shaft: what was just played, backwards. */
    void pullBack (float dt)
    {
        Tangle& t = tangle;
        const double step = (double) speed * (1.0 + 0.06 * std::sin (2.0 * kPiD * (double) t.wowPhase + 2.0)) * (double) t.pull;
        t.back -= step;
        t.backOld -= step;
        t.backFade = std::max (0.0f, t.backFade - dt / 0.05f);
        const double low = (double) oldest();
        if (t.backFade <= 0.0f && (t.backFrom - t.back > 7.0 * sr || t.back - low < 0.15 * sr))
        {
            // Back to where it was caught, over 50 ms.
            const double from = t.start - low > 0.5 * sr ? t.start : (double) written - kNear;
            if (from - low > 0.5 * sr) { t.backOld = t.back; t.back = t.backFrom = from; t.backFade = 1.0f; }
        }
        t.back = std::max (low, t.back);
        t.backOld = std::max (low, t.backOld);
        if (state == State::tangled)
            t.backLevel += (feel.pulledLevel * (t.act == Tangle::Act::winding ? smooth ((t.pile - 1.0f) / 8.0f) : 0.0f) - t.backLevel)
                           * std::min (1.0f, dt / 0.05f);
    }

    /** At the head while the tape is caught: the pulled side bursts through backwards, leaning left, and the side going forward ducks
        under it; off its track or slack, each side loses treble and then level (the right one first). */
    void caught (float* x)
    {
        Tangle& t = tangle;
        const float dt = 1.0f / sr, aBack = std::abs (speed) * t.pull;
        const float grip = std::min (1.0f, std::pow (std::max (0.0f, aBack), 0.7f));
        const float duck = 1.0f - 0.45f * std::clamp (t.pull - 0.25f, 0.0f, 1.0f);
        float rev[2] { 0.0f, 0.0f };
        if (t.backLevel > 1.0e-4f && aBack > 1.0e-4f && t.back - (double) oldest() > 64.0)
        {
            const float s = 0.5f - 0.5f * std::cos (kPiF * t.backFade);
            for (int ch = 0; ch < 2; ++ch)
            {
                rev[ch] = read (line[ch], t.back, aBack);
                if (s > 0.0f) rev[ch] += s * (read (line[ch], t.backOld, aBack) - rev[ch]);
                rev[ch] *= grip * t.backLevel;
            }
            rev[1] *= 0.45f;
        }
        for (int ch = 0; ch < 2; ++ch)
        {
            const float off = std::min (1.0f, t.climbed * (ch == 0 ? 0.65f : 1.0f) + 0.3f * t.loose);
            const float f = std::min (0.45f * sr, 16000.0f * std::pow (0.07f, off));
            const float k = 1.0f - std::exp (-2.0f * kPiF * f * dt);
            const float left = ch == 0 ? 1.0f - 0.25f * t.climbed * t.climbed : 1.0f - 0.75f * t.climbed * std::sqrt (t.climbed);
            const float in = x[ch] * left * duck + rev[ch];
            t.j1[ch] += (in - t.j1[ch]) * k;
            t.j2[ch] += (t.j1[ch] - t.j2[ch]) * k;
            x[ch] += (t.j2[ch] * (1.0f - 0.8f * t.lift) - x[ch]) * caughtMix;
        }
    }

    /** Motor off: friction takes the tape down a little faster at first. Works in both directions and from any speed. */
    void slow (float seconds)
    {
        const float from = std::max (1.0f, std::abs (speed));
        const float step = from / (seconds * sr) * (0.55f + 0.9f * std::min (1.0f, std::abs (speed) / from));
        speed = speed > 0.0f ? std::max (0.0f, speed - step) : std::min (0.0f, speed + step);
    }

    int64_t oldest() const { return std::max<int64_t> (0, written - size + 1024); }

    /** Band-limited read at a tape position; the kernel widens with the speed, so nothing folds back at 14 times normal. */
    float read (const std::vector<float>& l, double p, float a) const
    {
        const float scale = std::max (1.0f, a);
        const float reach = (float) kZero * scale;
        const int64_t from = std::max<int64_t> (0, (int64_t) std::ceil (p - reach)), to = std::min (written - 1, (int64_t) std::floor (p + reach));
        const float inv = (float) kRes / scale;
        float sum = 0.0f;
        int64_t j = from % size;
        for (int64_t k = from; k <= to; ++k)
        {
            const float x = std::abs ((float) ((double) k - p)) * inv;
            const int i = std::min ((int) x, kZero * kRes);
            sum += l[(size_t) j] * (kernel[(size_t) i] + (x - (float) i) * (kernel[(size_t) i + 1] - kernel[(size_t) i]));
            if (++j == size) j = 0;
        }
        return sum / scale;
    }

    void startKeySound()
    {
        wind = 0; fxTime = 0.0f; nextCrease = 0.05f; creaseTime = 10.0f; creaseLength = 0.02f; creaseDepth = creaseKick = 0.0f;
        walkFx = 0.0f; cut = 0.45f * sr;
        keyDice = rng ^ ((unsigned) written * 2654435761u) ^ 0x9e3779b9u;
        for (int c = 0; c < 2; ++c) f1[c] = f2[c] = 0.0f;
    }
    float keyRoll() { keyDice = keyDice * 1664525u + 1013904223u; return (float) (keyDice >> 8) * (1.0f / 16777216.0f); }

    void worn (float* x)
    {
        const float k = 1.0f - std::exp (-2.0f * kPiF * std::min (cut, 0.45f * sr) / sr);
        const float gain = 1.0f - 0.92f * std::clamp (loss, 0.0f, 1.0f);
        for (int ch = 0; ch < 2; ++ch)
        {
            f1[ch] += (x[ch] * gain - f1[ch]) * k;
            f2[ch] += (f1[ch] - f2[ch]) * k;
            x[ch] += (f2[ch] - x[ch]) * fxMix;
        }
    }

    void colour (float* x)
    {
        const float l = 1.0f - std::exp (-2.0f * kPiF * 6500.0f / sr), h = 1.0f - std::exp (-2.0f * kPiF * 350.0f / sr);
        for (int ch = 0; ch < 2; ++ch)
        {
            lp1[ch] += (x[ch] - lp1[ch]) * l;
            lp2[ch] += (lp1[ch] - lp2[ch]) * l;
            hp[ch] += (lp2[ch] - hp[ch]) * h;
            x[ch] += (lp2[ch] - hp[ch] - x[ch]) * windColour;
        }
    }

    static constexpr float kLand = 14.0f;   // how briskly F.FWD runs down into the present

    DeckFeel feel;
    float sr = 44100.0f;
    std::vector<float> line[2], kernel;
    int64_t size = 0, written = 0;
    double pos = 0.0;
    float speed = 1.0f, ramp = 0.0f, blend = 0.0f, levelNow = 1.0f, windColour = 0.0f, wobble = 0.0f;
    float lp1[2] {}, lp2[2] {}, hp[2] {};
    State state = State::live;
    int wind = 0;
    bool stopHeld = false, begin = false, trailing = false;
    unsigned rng = 22222u;
    Tangle tangle;
    float fxTime = 0.0f, fxMix = 0.0f, skew = 0.0f, skewTarget = 0.0f, loss = 0.0f, lossTarget = 0.0f, cut = 20000.0f, cutTarget = 20000.0f;
    float nextCrease = 0.0f, creaseTime = 10.0f, creaseLength = 0.02f, creaseDepth = 0.0f, creaseKick = 0.0f, walkFx = 0.0f;
    float f1[2] {}, f2[2] {};
    unsigned keyDice = 1u;
    bool flipHeld = false, halfHeld = false, crinkleHeld = false;
    float caughtMix = 0.0f;     // 0..1, the crossfade into what a caught tape sounds like
};
} // namespace kaset
