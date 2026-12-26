// rec_check: the camera's REC end to end, in real time and without a screen. The editor is open, REC is pressed through the
// camera controls, the processor plays three notes (at 1.0, 2.0 and 3.0 s) while blocks run at the audio clock's pace and the
// editor ticks at 30 Hz, REC is pressed again, and the file is left for ffprobe / ffmpeg to measure (tools: rec_check.sh).
//     rec_check <out dir>
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto out = juce::File::getCurrentWorkingDirectory().getChildFile (argc > 1 ? argv[1] : "out/rec");
    out.createDirectory();
    const double sr = 44100.0; const int bs = 512;
    JingFangProcessor proc;
    proc.setRateAndBufferSizeDetails (sr, bs);
    proc.prepareToPlay (sr, bs);
    std::unique_ptr<JingFangEditor> ed (static_cast<JingFangEditor*> (proc.createEditor()));
    ed->setSize (jfui::kW, jfui::kH);
    ed->setVisible (true);
    ed->showCameraPanel (true);

    auto& rec = ed->cameraPanelView().recKey();
    const bool baseline = argc > 2 && juce::String (argv[2]) == "norec";   // the editor's tick cost without REC, to compare
    if (! baseline)
    {
        rec.onClick();                               // REC, as a click on the key
        if (! proc.recorder.isRecording()) { std::printf ("[FAIL] REC did not start\n"); return 1; }
    }

    juce::AudioBuffer<float> buf (2, bs);
    const double secs = 4.0;
    const juce::int64 onsets[] = { (juce::int64) (1.0 * sr), (juce::int64) (2.0 * sr), (juce::int64) (3.0 * sr) };
    juce::int64 done = 0;
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    double lastTick = 0.0;
    int ticks = 0;
    while (true)
    {
        const double el = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
        if (el > secs) break;
        while ((double) done < el * sr)
        {
            juce::MidiBuffer m;
            for (auto on : onsets)
            {
                if (on >= done && on < done + bs) m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 120), (int) (on - done));
                const auto off = on + (juce::int64) (0.25 * sr);
                if (off >= done && off < done + bs) m.addEvent (juce::MidiMessage::noteOff (1, 60), (int) (off - done));
            }
            buf.clear();
            proc.processBlock (buf, m);
            done += bs;
        }
        if (el - lastTick >= 1.0 / 30.0)
        {
            lastTick = el;
            proc.runMessageWorkForTest();
            const double a = juce::Time::getMillisecondCounterHiRes();
            ed->tickForTest();
            const double b = juce::Time::getMillisecondCounterHiRes();
            static double worst = 0.0, sum = 0.0;
            worst = juce::jmax (worst, b - a); sum += b - a; ++ticks;
            if (ticks == 60 && ! baseline)
            {   // the window as the player sees it while it records (the camera's controls, REC lit)
                const auto shot = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
                const auto pf = out.getChildFile ("rec_window.png"); pf.deleteFile();
                juce::FileOutputStream os (pf); juce::PNGImageFormat().writeImageToStream (shot, os);
            }
            if (ticks % 30 == 0) std::printf ("  tick %d: mean %.1f ms, worst %.1f ms\n", ticks, sum / ticks, worst);
        }
        juce::MessageManager::getInstance()->runDispatchLoopUntil (1);
    }
    if (baseline) { std::printf ("baseline: %d ticks\n", ticks); ed.reset(); return 0; }
    rec.onClick();                                   // stop
    const auto f = proc.recorder.lastFile();
    std::printf ("ticks %d, dropped frames %d, dropped audio blocks %d\n", ticks, proc.recorder.droppedFrames(), proc.recorder.droppedAudio());
    if (! f.existsAsFile()) { std::printf ("[FAIL] no file: %s\n", proc.recorder.lastError().toRawUTF8()); return 1; }
    const auto dst = out.getChildFile ("rec_check.mp4");
    dst.deleteFile();
    f.moveFileTo (dst);
    std::printf ("[PASS] wrote %s (%lld bytes)\n", dst.getFullPathName().toRawUTF8(), (long long) dst.getSize());
    ed.reset();
    return 0;
}
