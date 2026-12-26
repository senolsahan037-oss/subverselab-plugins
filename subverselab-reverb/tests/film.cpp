/*  A live take for the films: a sound goes through the real processor while the real panel moves by itself, frame by frame.
    No mouse in the picture (owner). The camera is here too, so that the close shots are drawn, not blown up.
        film <in.wav> <out.wav | -> <score.txt> [from seconds] [to seconds]  > frames (1920 x 1080 bgra, 30 per second)
        film <in.wav> <out.wav> <score.txt> sound                              the sound alone, no picture
    Score, one line each, times in seconds of the film:
        set <id> <value>                  before the film starts
        <t> <id> <value> [seconds]        the control goes to the value, in that time
        <t> hover <id | ->                the line at the bottom left explains that control
        <t> cam <x> <y> <zoom> <seconds>  the camera goes there (panel units; zoom 1 = the whole panel)
        <t> dim <0..1> <seconds>          the picture goes dark                                                                  */
#include <JuceHeader.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

struct Move { double t = 0, len = 0; juce::String what, id; std::array<float, 3> to {}, start {}; int state = 0; };

int main (int argc, char** argv)
{
    if (argc < 4) return 2;
    juce::ScopedJuceInitialiser_GUI init;
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> in (fm.createReaderFor (juce::File (juce::String (argv[1]))));
    if (! in) { std::fprintf (stderr, "cannot read %s\n", argv[1]); return 2; }
    const bool soundOnly = argc > 4 && juce::String (argv[4]) == "sound";
    constexpr int W = 1920, H = 1080, parts = 5;
    const double sr = in->sampleRate, fps = 30.0;
    const int sub = juce::roundToInt (sr / fps / parts);
    KubbeProcessor proc;
    KubbeEditor ed (proc);
    ed.setVisible (true);
    for (auto& k : ed.allKnobs()) k->glideHidden = true;

    std::vector<Move> moves;
    juce::StringArray lines; lines.addLines (juce::File (juce::String (argv[3])).loadFileAsString());
    for (auto& l : lines)
    {
        juce::StringArray w; w.addTokens (l.upToFirstOccurrenceOf ("#", false, false), " ", ""); w.removeEmptyStrings();
        if (w.size() < 3) continue;
        Move m; m.what = w[1];
        if (w[0] == "set") { m.id = w[1]; m.what = "param"; m.to[0] = w[2].getFloatValue(); m.t = -1.0; }
        else
        {
            m.t = w[0].getDoubleValue();
            if (m.what == "hover") m.id = w[2];
            else if (m.what == "cam") { for (int i = 0; i < 3; ++i) m.to[(size_t) i] = w[2 + i].getFloatValue(); m.len = w[5].getDoubleValue(); }
            else if (m.what == "dim") { m.to[0] = w[2].getFloatValue(); m.len = w[3].getDoubleValue(); }
            else { m.id = w[1]; m.what = "param"; m.to[0] = w[2].getFloatValue(); m.len = w[3].getDoubleValue(); }
        }
        if (m.what == "param" && proc.apvts.getParameter (m.id) == nullptr) { std::fprintf (stderr, "no parameter %s\n", m.id.toRawUTF8()); return 2; }
        moves.push_back (m);
    }

    const int frames = (int) ((double) in->lengthInSamples / sr * fps);
    const int first = argc > 4 && ! soundOnly ? juce::roundToInt (std::atof (argv[4]) * fps) : 0, last = argc > 5 ? juce::jmin (frames, juce::roundToInt (std::atof (argv[5]) * fps)) : frames;
    std::array<float, 3> cam { 560.0f, 220.0f, 1.0f }; std::array<float, 3> dim {};

    auto advance = [&] (double t)
    {
        for (auto& m : moves)
        {
            if (m.state == 2 || t < m.t) continue;
            auto* p = m.what == "param" ? proc.apvts.getParameter (m.id) : nullptr;
            if (m.state == 0) { m.start = p != nullptr ? std::array<float, 3> { p->getValue() } : m.what == "cam" ? cam : dim; m.state = 1; }
            const double x = m.len > 0 ? juce::jmin (1.0, (t - m.t) / m.len) : 1.0; const float e = (float) (x * x * (3.0 - 2.0 * x));
            if (p != nullptr) { const float b = p->convertTo0to1 (m.to[0]); p->setValueNotifyingHost (x >= 1.0 ? b : m.start[0] + (b - m.start[0]) * e); }
            else if (m.what == "hover") ed.hover (m.id == "-" ? nullptr : ed.knob (m.id) != nullptr ? (juce::Component*) ed.knob (m.id) : ed.spot (m.id));
            else { auto& v = m.what == "cam" ? cam : dim; for (size_t i = 0; i < 3; ++i) v[i] = m.start[i] + (m.to[i] - m.start[i]) * e; }
            if (x >= 1.0) m.state = 2;
        }
    };
    advance (-0.5);
    proc.setRateAndBufferSizeDetails (sr, sub);
    proc.prepareToPlay (sr, sub);
    ed.tickForTest(); ed.settle();

    std::unique_ptr<juce::AudioFormatWriter> out;
    if (juce::String (argv[2]) != "-")
    {
        juce::File f { juce::String (argv[2]) }; f.deleteFile();
        std::unique_ptr<juce::OutputStream> os (new juce::FileOutputStream (f));
        out = juce::WavAudioFormat().createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (24));
    }
    juce::AudioBuffer<float> buf (2, sub); juce::MidiBuffer midi;
    std::vector<uint8_t> raw ((size_t) (W * H * 4));
    juce::Image img (juce::Image::ARGB, W, H, true, juce::SoftwareImageType());

    // The number a knob leaves on the display goes by the clock on the wall: keep real time, from three seconds before the first frame.
    const int walk = juce::jmax (0, first - 90); double wall = 0;
    for (int i = 0; i < last; ++i)
    {
        const juce::ScopedAutoReleasePool pool;   // no message loop here to give the drawing's memory back
        if (! soundOnly && i >= walk)
        {
            const double now = juce::Time::getMillisecondCounterHiRes(), due = i == walk ? now : wall + 1000.0 / fps;
            if (due > now) juce::Thread::sleep (juce::roundToInt (due - now));
            wall = juce::jmax (due, now);
        }
        for (int s = 0; s < parts; ++s)
        {
            advance ((i + (double) s / parts) / fps);
            buf.clear();
            in->read (&buf, 0, sub, (juce::int64) (i * parts + s) * sub, true, true);
            proc.processBlock (buf, midi);
            if (out != nullptr && i >= first) out->writeFromAudioSampleBuffer (buf, 0, sub);
        }
        if (soundOnly) continue;
        ed.tickForTest();
        if (i < first) continue;
        if (i == first) ed.settle();

        {
            juce::Graphics g (img);
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0d1412), W / 2.0f, H / 2.0f, juce::Colour (0xff040605), 0.0f, 0.0f, true));
            g.fillAll();
            const float scale = cam[2] * 1840.0f / 1120.0f, vw = W / scale, vh = H / scale;
            auto centre = [] (float c, float view, float size) { return view >= size ? size / 2.0f : juce::jlimit (view / 2.0f, size - view / 2.0f, c); };
            const float cx = cam[2] <= 1.001f ? 560.0f : centre (cam[0], vw, 1120.0f), cy = centre (cam[1], vh, 440.0f);
            const float x0 = W / 2.0f - cx * scale, y0 = H / 2.0f - cy * scale;
            for (int k = 10; k > 0; --k) { g.setColour (juce::Colours::black.withAlpha (0.07f)); g.fillRoundedRectangle (juce::Rectangle<float> (x0, y0 + 12.0f, 1120.0f * scale, 440.0f * scale).expanded ((float) k * 3.0f), (float) k * 3.0f); }
            {
                juce::Graphics::ScopedSaveState state (g);
                g.setColour (juce::Colours::black);   // opaque again: pictures are drawn with the opacity of the last colour
                g.addTransform (juce::AffineTransform::scale (scale).translated (x0, y0));
                ed.paintEntireComponent (g, true);
            }
            if (dim[0] > 0.001f) g.fillAll (juce::Colour (0xff040605).withAlpha (dim[0]));
        }
        const juce::Image::BitmapData d (img, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < H; ++y) std::memcpy (raw.data() + y * W * 4, d.getLinePointer (y), (size_t) W * 4);
        if (std::fwrite (raw.data(), 1, raw.size(), stdout) != raw.size()) return 3;
    }
    std::fprintf (stderr, "film: frames %d to %d\n", first, last);
    return 0;
}
