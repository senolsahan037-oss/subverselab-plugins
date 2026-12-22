#pragma once

#include <algorithm>
#include <cmath>

/*  TABAN 2 engine: a two-way limiter. Plain C++, no JUCE.

    It rides the gain so the short-term level sits at TARGET: a passage under TARGET is lifted (at most LIFT dB),
    a passage over it is pulled down (at most CUT dB). It moves like a hand on a fader, not like a compressor:
    the gain glides with the SPEED time (pulling down twice as fast as lifting), it does not follow the waveform.

    Detector (side chain only, the audio path is never filtered): each channel through a 2nd-order high-pass at
    kDetHpHz, so bass and plosives do not steer the ride; power averaged over the channels (stereo linked); a
    one-pole mean square over kRmsMs. Its level in dB is what the IN bar and TARGET are measured in.

    Pauses: under the gate (TARGET - LIFT - kGateBelowDb, never under kGateFloorDb) the ride holds its gain, so
    breaths, room tone and the end of a tail are not dragged up, and the gain does not wander in a pause. The gate
    reads a fast detector (kFastMs), and while the fast level is kDropDb under the short-term one (a sound ending) the
    ride does not lift: the short-term detector's own fall is not mistaken for a quiet passage.

    Voice gate (relative, 15 Dec 2026): the absolute gate alone let the gaps between syllables and the tails of words
    (often 15-25 dB under the vowels but above the gate) count as quiet passages, so the ride climbed to LIFT in every
    gap and the IN bar sat on its floor. A phrase level follows the short-term level up at once and falls at
    kRefFallDbPerS; while the short-term level is kRelGateDb or more under it, the ride holds as in a pause. A gap
    lasts a fraction of a second and stays held; a passage that really is quieter pulls the phrase level down within
    about a second and is ridden as before. In the same way the ride does not lift while the fast level is kDropDb over
    the short-term one (a sound starting): the short-term detector's rise is not mistaken for a quiet passage either.

    Peak guard: a lift never pushes a sudden loud sound over the ceiling (TARGET + kCrestDb, at most 0 dBFS).
    A sample-peak detector (instant attack, 20 ms hold, 60 ms release, the 1.x detector) caps the lift on the
    current sample, so |out| <= max(|in|, ceiling) holds on every sample before OUTPUT. The ceiling follows TARGET
    down at the ride's pull-down speed (up at once), so moving TARGET never yanks the gain.

    LIFT and CUT at 0 with OUTPUT at 0 dB, or IN off: the output is the input bit for bit. Zero latency.
*/
namespace svl {

class TabanEngine {
public:
    static constexpr float kMaxRangeDb   = 24.0f;    // LIFT and CUT top
    static constexpr float kCrestDb      = 12.0f;    // the peak guard's ceiling above TARGET
    static constexpr float kGateBelowDb  = 12.0f;    // pause = this far under what a full lift can reach
    static constexpr float kGateFloorDb  = -80.0f;   // never ride anything quieter than this
    static constexpr float kDetHpHz      = 100.0f;
    static constexpr float kRmsMs        = 40.0f;
    static constexpr float kFastMs       = 5.0f;     // gate and sound-ending detector
    static constexpr float kDropDb       = 6.0f;
    static constexpr float kHoldMs       = 20.0f;    // peak guard
    static constexpr float kReleaseMs    = 60.0f;
    static constexpr float kParamMs      = 20.0f;    // OUTPUT smoothing
    static constexpr float kBypassMs     = 10.0f;    // IN crossfade
    static constexpr float kDownFaster   = 2.0f;     // pulling down is this much faster than lifting
    static constexpr float kRelGateDb    = 10.0f;    // voice gate: hold while this far under the phrase level (the -10 LU of loudness gating)
    static constexpr float kRefFallDbPerS = 6.0f;    // the phrase level's fall

    struct Parameters {
        float targetDb = -18.0f;  // -40 .. 0 dBFS (short-term level)
        float liftDb   = 12.0f;   // 0 .. 24 dB: most the ride raises
        float cutDb    = 12.0f;   // 0 .. 24 dB: most the ride lowers
        float speedMs  = 250.0f;  // 20 .. 2000 ms: the ride's time constant when lifting
        float outputDb = 0.0f;    // -12 .. +12 dB
        bool enabled = true;
    };

    void prepare (double sampleRate, int /*maxBlockSize*/)
    {
        m_sampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
        const float fs = (float) m_sampleRate;
        m_holdSamples = (int) std::lround (kHoldMs * 0.001f * fs);
        m_releaseCoef = std::exp (-1.0f / (kReleaseMs * 0.001f * fs));
        m_paramCoef   = std::exp (-1.0f / (kParamMs * 0.001f * fs));
        m_rmsCoef     = std::exp (-1.0f / (kRmsMs * 0.001f * fs));
        m_fastCoef    = std::exp (-1.0f / (kFastMs * 0.001f * fs));
        m_bypassStep  = 1.0f / std::max (1.0f, kBypassMs * 0.001f * fs);
        m_refFallPerSample = kRefFallDbPerS / fs;
        designHighPass (kDetHpHz, fs);
        m_lastSpeed = -1.0f;
        reset();
    }

    /** Clears the detectors and the ride; the next block starts with its parameters already in place. */
    void reset()
    {
        for (auto& s : m_hp) s = {};
        for (auto& s : m_hpOut) s = {};
        m_ms = m_msFast = m_msOut = 0.0;
        m_ceilDb = 999.0f;
        m_peak = 0.0f;
        m_hold = 0;
        m_rideDb = 0.0f;
        m_refDb = -200.0f;
        m_primed = false;
        m_gainDb = 0.0f;
        m_inDb = m_outDb = -200.0f;
        m_outPeak = 0.0f;
        m_paused = false;
    }

    int getLatencySamples() const { return 0; }

    /** The gain applied at the end of the last block, dB (+ lifting, - cutting; IN blend and peak guard included). */
    float getGainDb() const { return m_gainDb; }
    /** Detector level (short-term, high-passed) of the input / output at the end of the last block, dBFS. */
    float getInputLevelDb() const { return m_inDb; }
    float getOutputLevelDb() const { return m_outDb; }
    /** Sample peak of the output during the last block (linear). */
    float getOutputPeak() const { return m_outPeak; }
    /** True when the last block ended in a pause (under the gate: the ride holds). */
    bool isHolding() const { return m_paused; }

    void process (const float* const* inputs, float* const* outputs, int numChannels, int numSamples, const Parameters& p)
    {
        if (numChannels <= 0 || numSamples <= 0)
            return;

        const float target  = std::clamp (p.targetDb, -60.0f, 0.0f);
        const float lift    = std::clamp (p.liftDb, 0.0f, kMaxRangeDb);
        const float cut     = std::clamp (p.cutDb, 0.0f, kMaxRangeDb);
        const float gateDb  = std::max (kGateFloorDb, target - lift - kGateBelowDb);
        const double gateMs = std::pow (10.0, gateDb * 0.1);
        const float ceilTargetDb = std::min (0.0f, target + kCrestDb);
        const double dropRatio = std::pow (10.0, -kDropDb * 0.1);
        const float outTarget = std::pow (10.0f, std::clamp (p.outputDb, -12.0f, 12.0f) * 0.05f);
        const float mixTarget = p.enabled ? 1.0f : 0.0f;
        const bool riding = lift > 0.0f || cut > 0.0f;

        const float speed = std::clamp (p.speedMs, 1.0f, 10000.0f);
        if (speed < m_lastSpeed || speed > m_lastSpeed)   // recompute only when the value changed
        {
            const float fs = (float) m_sampleRate;
            m_upCoef   = 1.0f - std::exp (-1.0f / (speed * 0.001f * fs));
            m_downCoef = 1.0f - std::exp (-1.0f / (speed / kDownFaster * 0.001f * fs));
            m_lastSpeed = speed;
        }

        if (! m_primed)
        {
            m_outGain = outTarget;
            m_mix = mixTarget;
            m_ceilDb = ceilTargetDb;
            m_primed = true;
        }

        const int nIn = std::min (numChannels, 2);
        const float* inL = inputs[0];
        const float* inR = nIn > 1 ? inputs[1] : inputs[0];
        float* outL = outputs[0];
        float* outR = numChannels > 1 ? outputs[1] : nullptr;

        float outPeak = 0.0f, lastGain = 1.0f;

        for (int i = 0; i < numSamples; ++i)
        {
            float xL = inL[i], xR = inR[i];
            const bool finite = std::abs (xL) < 1.0e6f && std::abs (xR) < 1.0e6f;   // false for NaN / Inf too
            const float dL = finite ? xL : 0.0f, dR = finite ? xR : 0.0f;

            m_outGain = smoothTo (m_outGain, outTarget, m_paramCoef, 1.0e-6f);
            if (m_mix < mixTarget || m_mix > mixTarget)
                m_mix = mixTarget > m_mix ? std::min (mixTarget, m_mix + m_bypassStep) : std::max (mixTarget, m_mix - m_bypassStep);

            // Detector: high-passed, power averaged over the channels, short-term mean square.
            const double hL = highPass (m_hp[0], dL), hR = nIn > 1 ? highPass (m_hp[1], dR) : hL;
            const double pw = (hL * hL + hR * hR) * 0.5;
            m_ms = pw + (m_ms - pw) * m_rmsCoef;
            m_msFast = pw + (m_msFast - pw) * m_fastCoef;
            if (m_ms < 1.0e-30) m_ms = 0.0;
            if (m_msFast < 1.0e-30) m_msFast = 0.0;

            // The guard's ceiling: up at once, down at the pull-down speed.
            if (ceilTargetDb >= m_ceilDb) m_ceilDb = ceilTargetDb;
            else m_ceilDb += (ceilTargetDb - m_ceilDb) * m_downCoef;

            // Peak guard detector (raw signal): instant attack, hold, release.
            const float a = std::max (std::abs (dL), std::abs (dR));
            if (a >= m_peak)      { m_peak = a; m_hold = m_holdSamples; }
            else if (m_hold > 0)  { --m_hold; }
            else                  { m_peak = std::max (a, m_peak * m_releaseCoef); if (m_peak < 1.0e-20f) m_peak = 0.0f; }

            // The ride: towards TARGET within -CUT .. +LIFT; held in a pause.
            float gain = 1.0f;
            if (riding)
            {
                const float levelDb = m_ms > 0.0 ? (float) (10.0 * std::log10 (m_ms)) : -300.0f;
                m_refDb = levelDb >= m_refDb ? levelDb : m_refDb - m_refFallPerSample;
                m_paused = m_msFast < gateMs || m_ms < gateMs || levelDb < m_refDb - kRelGateDb;
                if (! m_paused)
                {
                    const float want = std::clamp (target - levelDb, -cut, lift);
                    const bool ending   = m_msFast < m_ms * dropRatio;
                    const bool starting = m_msFast * dropRatio > m_ms;   // a sound starting: the short-term level lags it
                    if (want < m_rideDb)                m_rideDb += (want - m_rideDb) * m_downCoef;
                    else if (! ending && ! starting)    m_rideDb += (want - m_rideDb) * m_upCoef;
                }
                m_rideDb = std::clamp (m_rideDb, -cut, lift);   // a range turned down takes the ride with it
                if (m_rideDb < 0.0f || m_rideDb > 0.0f)   // exactly 0 dB = exactly unity (bit-identical pass-through)
                {
                    gain = std::pow (10.0f, m_rideDb * 0.05f);
                    if (gain > 1.0f && m_peak > 0.0f)
                        gain = std::max (1.0f, std::min (gain, std::pow (10.0f, m_ceilDb * 0.05f) / m_peak));   // lifts only
                }
            }
            else
            {
                m_rideDb = 0.0f;
                m_refDb = -200.0f;
                m_paused = false;
            }

            const float wet = gain * m_outGain;
            float yL, yR;
            if (m_mix >= 1.0f)      { yL = xL * wet; yR = xR * wet; }
            else if (m_mix <= 0.0f) { yL = xL; yR = xR; }
            else
            {
                const float k = 1.0f + m_mix * (wet - 1.0f);
                yL = xL * k; yR = xR * k;
            }
            lastGain = 1.0f + m_mix * (gain - 1.0f);

            outL[i] = yL;
            if (outR != nullptr) outR[i] = nIn > 1 ? yR : yL;

            // Output meter: the same detector on what leaves (finite samples only).
            const float oL = finite ? yL : 0.0f, oR = finite ? yR : 0.0f;
            const double gL = highPass (m_hpOut[0], oL), gR = nIn > 1 ? highPass (m_hpOut[1], oR) : gL;
            m_msOut = (gL * gL + gR * gR) * 0.5 + (m_msOut - (gL * gL + gR * gR) * 0.5) * m_rmsCoef;
            if (m_msOut < 1.0e-30) m_msOut = 0.0;
            outPeak = std::max (outPeak, std::max (std::abs (oL), std::abs (oR)));
        }

        // Channels past the second are passed through untouched.
        for (int ch = 2; ch < numChannels; ++ch)
            if (inputs[ch] != outputs[ch])
                std::copy (inputs[ch], inputs[ch] + numSamples, outputs[ch]);

        m_gainDb  = lastGain > 0.0f ? 20.0f * std::log10 (lastGain) : 0.0f;
        m_inDb    = m_ms > 0.0 ? (float) (10.0 * std::log10 (m_ms)) : -200.0f;
        m_outDb   = m_msOut > 0.0 ? (float) (10.0 * std::log10 (m_msOut)) : -200.0f;
        m_outPeak = outPeak;
    }

private:
    struct Biquad { double z1 = 0.0, z2 = 0.0; };

    void designHighPass (float hz, float fs)
    {
        // RBJ cookbook high-pass, Q = 1/sqrt(2) (Butterworth).
        const double w0 = 2.0 * 3.14159265358979323846 * std::min ((double) hz, 0.45 * fs) / fs;
        const double cw = std::cos (w0), alpha = std::sin (w0) / (2.0 * 0.70710678118654752);
        const double a0 = 1.0 + alpha;
        m_b0 = (1.0 + cw) * 0.5 / a0; m_b1 = -(1.0 + cw) / a0; m_b2 = m_b0;
        m_a1 = -2.0 * cw / a0;        m_a2 = (1.0 - alpha) / a0;
    }

    double highPass (Biquad& s, double x) const
    {
        // Transposed direct form II.
        const double y = m_b0 * x + s.z1;
        s.z1 = m_b1 * x - m_a1 * y + s.z2;
        s.z2 = m_b2 * x - m_a2 * y;
        return y;
    }

    static float smoothTo (float v, float target, float coef, float snap)
    {
        if (! (v < target || v > target)) return v;
        v = target + (v - target) * coef;
        return std::abs (v - target) < snap ? target : v;
    }

    double m_sampleRate = 44100.0;
    double m_b0 = 1.0, m_b1 = 0.0, m_b2 = 0.0, m_a1 = 0.0, m_a2 = 0.0;
    Biquad m_hp[2], m_hpOut[2];
    double m_ms = 0.0, m_msFast = 0.0, m_msOut = 0.0;
    float m_rmsCoef = 0.0f, m_fastCoef = 0.0f, m_ceilDb = 999.0f;
    float m_refDb = -200.0f, m_refFallPerSample = 0.0f;
    int m_holdSamples = 0, m_hold = 0;
    float m_releaseCoef = 0.0f, m_paramCoef = 0.0f, m_bypassStep = 1.0f;
    float m_upCoef = 0.0f, m_downCoef = 0.0f, m_lastSpeed = -1.0f;
    float m_peak = 0.0f, m_rideDb = 0.0f;
    float m_outGain = 1.0f, m_mix = 1.0f;
    bool m_primed = false, m_paused = false;
    float m_gainDb = 0.0f, m_inDb = -200.0f, m_outDb = -200.0f, m_outPeak = 0.0f;
};

} // namespace svl
