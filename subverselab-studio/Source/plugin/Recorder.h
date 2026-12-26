// The camera's recorder (owner 8 Dec 2026: "kaydetmezse bir işe yaramaz"): REC on the camera controls writes what the window
// shows (the camera's view, without the camera controls) and the plug-in's own output to one video file, so a lesson or a demo
// needs no screen recorder.
//
//   Recorder     owned by the processor. The audio thread hands it every block (lock-free FIFO, nothing allocated there); the
//                editor hands it a picture on each 30 Hz tick; a writer thread drains both into a VideoWriter.
//                Video timestamps come from the wall clock since REC, audio timestamps from the samples written.
//   VideoWriter  the platform encoder: H.264 video + AAC audio in an .mp4 (macOS: AVAssetWriter, Windows: Media Foundation).
#pragma once
#include <JuceHeader.h>
#include <atomic>
#include <deque>
#include <mutex>

namespace jfrec
{
class VideoWriter
{
public:
    virtual ~VideoWriter() = default;
    /** called on the writer thread; w and h even, audio interleaved float at sampleRate (44.1 or 48 kHz), 2 channels */
    virtual bool open (const juce::File& file, int w, int h, int fps, double sampleRate, juce::String& error) = 0;
    /** a w x h picture shown at `seconds` after REC */
    virtual bool addFrame (const juce::Image& picture, double seconds) = 0;
    /** `frames` stereo frames starting at frame `start` of the recording */
    virtual bool addAudio (const float* interleaved, int frames, juce::int64 start) = 0;
    /** finishes the file; false when the file is not usable */
    virtual bool close (juce::String& error) = 0;
    static std::unique_ptr<VideoWriter> create();
};

class Recorder : private juce::Thread
{
public:
    Recorder();
    ~Recorder() override;

    /** message thread: starts a recording of w x h pictures and the output at the processor's sample rate; false + error if it cannot */
    bool start (const juce::File& file, int w, int h, double sampleRate, juce::String& error);
    /** message thread: stops and finishes the file (waits for the encoder, a few seconds at most) */
    void stop();
    bool isRecording() const noexcept { return recording.load(); }
    /** seconds since REC */
    double seconds() const;
    int width() const noexcept { return vw; }
    int height() const noexcept { return vh; }

    /** audio thread: the block as it leaves the plug-in (real-time safe) */
    void pushAudio (const juce::AudioBuffer<float>& buffer, int numSamples) noexcept;
    /** message thread: the picture of this tick (w x h, or it is scaled) */
    void pushFrame (const juce::Image& picture);

    juce::File lastFile() const;
    juce::String lastError() const;
    /** pictures and audio blocks dropped because the encoder fell behind (0 in a healthy recording) */
    int droppedFrames() const noexcept { return framesDropped.load(); }
    int droppedAudio() const noexcept { return audioDropped.load(); }

    /** where a new recording goes: ~/Movies/JING FANG (Windows: Videos\JING FANG), named by the time */
    static juce::File nextFile();

private:
    void run() override;
    void drainAudio (bool all);

    std::unique_ptr<VideoWriter> writer;
    std::atomic<bool> recording { false }, audioOn { false }, opened { false };
    juce::WaitableEvent openDone;
    juce::String openError;
    juce::File file;
    int vw = 0, vh = 0, decim = 1;
    double rate = 48000.0, writeRate = 48000.0, t0 = 0.0;

    // audio: stereo interleaved, ~10 s
    static constexpr int kFifoFrames = 48000 * 10;
    juce::AbstractFifo fifo { kFifoFrames };
    std::vector<float> fifoBuf;
    std::vector<float> chunk;
    juce::int64 audioWritten = 0;          // frames handed to the writer (after decimation)
    float decimAcc[2] { 0.0f, 0.0f };
    int decimCount = 0;
    std::atomic<int> framesDropped { 0 }, audioDropped { 0 };

    std::mutex frameLock;
    std::deque<std::pair<juce::Image, double>> frames;

    mutable std::mutex infoLock;
    juce::File doneFile;
    juce::String doneError;
};
} // namespace jfrec
