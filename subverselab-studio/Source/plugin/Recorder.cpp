#include "Recorder.h"

namespace jfrec
{
Recorder::Recorder() : juce::Thread ("JING FANG recorder")
{
    fifoBuf.resize ((size_t) kFifoFrames * 2);
    chunk.resize (4096 * 2);
}

Recorder::~Recorder() { stop(); }

juce::File Recorder::nextFile()
{
   #if JUCE_WINDOWS
    auto dir = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Videos").getChildFile ("JING FANG");
   #else
    auto dir = juce::File::getSpecialLocation (juce::File::userMoviesDirectory).getChildFile ("JING FANG");
   #endif
    dir.createDirectory();
    const auto name = "JING FANG " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S");
    return dir.getNonexistentChildFile (name, ".mp4", false);
}

bool Recorder::start (const juce::File& f, int w, int h, double sampleRate, juce::String& error)
{
    if (recording.load()) return true;
    stopThread (2000);
    writer = VideoWriter::create();
    if (writer == nullptr) { error = "Recording is not available on this system."; return false; }
    file = f;
    vw = (w / 2) * 2; vh = (h / 2) * 2;
    rate = sampleRate > 0.0 ? sampleRate : 48000.0;
    // AAC takes 44.1 / 48 kHz: higher host rates are averaged down by a whole factor (88.2 -> 44.1, 96 / 192 -> 48)
    decim = rate > 50000.0 ? juce::jmax (1, juce::roundToInt (rate / 48000.0)) : 1;
    if (rate > 50000.0 && std::abs (rate / 44100.0 - std::round (rate / 44100.0)) < 1.0e-6) decim = juce::roundToInt (rate / 44100.0);
    writeRate = rate / (double) decim;
    fifo.reset();
    audioWritten = 0; decimCount = 0; decimAcc[0] = decimAcc[1] = 0.0f;
    framesDropped = 0; audioDropped = 0;
    { std::lock_guard<std::mutex> l (frameLock); frames.clear(); }
    { std::lock_guard<std::mutex> l (infoLock); doneFile = juce::File(); doneError = {}; }
    openDone.reset(); opened = false; openError = {};
    t0 = juce::Time::getMillisecondCounterHiRes();
    startThread (juce::Thread::Priority::high);
    if (! openDone.wait (5000) || ! opened.load())
    {
        error = openError.isNotEmpty() ? openError : juce::String ("The video file could not be opened.");
        signalThreadShouldExit(); stopThread (3000);
        writer.reset();
        return false;
    }
    t0 = juce::Time::getMillisecondCounterHiRes();
    audioOn = true;
    recording = true;
    return true;
}

void Recorder::stop()
{
    if (! recording.load() && ! isThreadRunning()) return;
    audioOn = false;
    recording = false;
    signalThreadShouldExit();
    notify();
    stopThread (15000);
    writer.reset();
}

double Recorder::seconds() const
{
    return recording.load() ? (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0 : 0.0;
}

juce::File Recorder::lastFile() const { std::lock_guard<std::mutex> l (infoLock); return doneFile; }
juce::String Recorder::lastError() const { std::lock_guard<std::mutex> l (infoLock); return doneError; }

void Recorder::pushAudio (const juce::AudioBuffer<float>& buffer, int n) noexcept
{
    if (! audioOn.load (std::memory_order_acquire) || n <= 0 || buffer.getNumChannels() < 1) return;
    const float* L = buffer.getReadPointer (0);
    const float* R = buffer.getNumChannels() > 1 ? buffer.getReadPointer (1) : L;
    if (fifo.getFreeSpace() < n) { audioDropped.fetch_add (1); return; }
    int s1, n1, s2, n2;
    fifo.prepareToWrite (n, s1, n1, s2, n2);
    for (int i = 0; i < n1; ++i) { fifoBuf[(size_t) (s1 + i) * 2] = L[i]; fifoBuf[(size_t) (s1 + i) * 2 + 1] = R[i]; }
    for (int i = 0; i < n2; ++i) { fifoBuf[(size_t) (s2 + i) * 2] = L[n1 + i]; fifoBuf[(size_t) (s2 + i) * 2 + 1] = R[n1 + i]; }
    fifo.finishedWrite (n1 + n2);
}

void Recorder::pushFrame (const juce::Image& picture)
{
    if (! recording.load() || ! picture.isValid()) return;
    const double t = seconds();
    juce::Image img = picture;
    if (img.getWidth() != vw || img.getHeight() != vh) img = img.rescaled (vw, vh, juce::Graphics::mediumResamplingQuality);
    if (img.getFormat() != juce::Image::ARGB) img = img.convertedToFormat (juce::Image::ARGB);
    {
        std::lock_guard<std::mutex> l (frameLock);
        if (frames.size() >= 8) { frames.pop_front(); framesDropped.fetch_add (1); }
        frames.emplace_back (img, t);
    }
    notify();
}

void Recorder::drainAudio (bool all)
{
    for (;;)
    {
        const int ready = fifo.getNumReady();
        if (ready <= 0 || (! all && ready < 512)) return;
        const int take = juce::jmin (ready, 4096);
        int s1, n1, s2, n2;
        fifo.prepareToRead (take, s1, n1, s2, n2);
        int out = 0;
        auto feed = [&] (int start, int count)
        {
            for (int i = 0; i < count; ++i)
            {
                const float l = fifoBuf[(size_t) (start + i) * 2], r = fifoBuf[(size_t) (start + i) * 2 + 1];
                if (decim == 1) { chunk[(size_t) out * 2] = l; chunk[(size_t) out * 2 + 1] = r; ++out; continue; }
                decimAcc[0] += l; decimAcc[1] += r;
                if (++decimCount == decim)
                {
                    chunk[(size_t) out * 2] = decimAcc[0] / (float) decim; chunk[(size_t) out * 2 + 1] = decimAcc[1] / (float) decim;
                    ++out; decimCount = 0; decimAcc[0] = decimAcc[1] = 0.0f;
                }
            }
        };
        feed (s1, n1); feed (s2, n2);
        fifo.finishedRead (n1 + n2);
        if (out > 0)
        {
            if (! writer->addAudio (chunk.data(), out, audioWritten)) audioDropped.fetch_add (1);
            audioWritten += out;
        }
    }
}

void Recorder::run()
{
    {
        juce::String err;
        const bool ok = writer->open (file, vw, vh, 30, writeRate, err);
        openError = err;
        opened = ok;
        openDone.signal();
        if (! ok) return;
    }
    for (;;)
    {
        const bool ending = threadShouldExit();
        drainAudio (ending);
        for (;;)
        {
            std::pair<juce::Image, double> f;
            {
                std::lock_guard<std::mutex> l (frameLock);
                if (frames.empty()) break;
                f = frames.front(); frames.pop_front();
            }
            if (! writer->addFrame (f.first, f.second)) framesDropped.fetch_add (1);
        }
        if (ending) break;
        wait (10);
    }
    juce::String err;
    const bool ok = writer->close (err);
    std::lock_guard<std::mutex> l (infoLock);
    doneFile = ok ? file : juce::File();
    doneError = ok ? juce::String() : (err.isNotEmpty() ? err : juce::String ("The video file could not be finished."));
}
} // namespace jfrec
