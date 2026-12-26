// Windows VideoWriter: Media Foundation sink writer, H.264 + AAC in an .mp4. Runs on the recorder's writer thread (COM is
// initialised there in open and released in close). Built by the Windows CI only; not compiled on the Mac.
#ifdef _WIN32
// Windows' headers first and no `using namespace juce` here (wingdi's Rectangle, min / max macros)
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <cstdint>
#include <cstring>
#include <cmath>
#define DONT_SET_USING_JUCE_NAMESPACE 1
#include "Recorder.h"

namespace jfrec
{
namespace
{
template <typename T> void safeRelease (T*& p) { if (p != nullptr) { p->Release(); p = nullptr; } }

class WinVideoWriter : public VideoWriter
{
public:
    ~WinVideoWriter() override { shutdown(); }

    bool open (const juce::File& f, int w, int h, int fps, double sampleRate, juce::String& error) override
    {
        // a failed open ends here, on the writer thread: the Recorder then drops the writer on the message thread, where CoUninitialize
        // would take COM away from JUCE's own window (22 Dec 2026 review; the Mac path has no such step)
        const bool ok = start (f, w, h, fps, sampleRate, error);
        if (! ok) { writing = false; shutdown(); }
        return ok;
    }

private:
    bool start (const juce::File& f, int w, int h, int fps, double sampleRate, juce::String& error)
    {
        W = w; H = h; FPS = fps; sr = (UINT32) std::lround (sampleRate);
        // delay-loaded (CMakeLists): look first, a missing DLL would otherwise end the host at the first MF call
        if (LoadLibraryW (L"mfplat.dll") == nullptr || LoadLibraryW (L"mfreadwrite.dll") == nullptr) { error = "Media Foundation is not available."; return false; }
        coInit = SUCCEEDED (CoInitializeEx (nullptr, COINIT_MULTITHREADED));
        coThread = GetCurrentThreadId();
        if (FAILED (MFStartup (MF_VERSION))) { error = "Media Foundation is not available."; return false; }
        mfStarted = true;
        f.deleteFile();

        IMFAttributes* attr = nullptr;
        if (FAILED (MFCreateAttributes (&attr, 2)) || attr == nullptr) { error = "Media Foundation is not available."; return false; }
        attr->SetUINT32 (MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
        attr->SetUINT32 (MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
        const HRESULT hr = MFCreateSinkWriterFromURL (f.getFullPathName().toWideCharPointer(), nullptr, attr, &sink);
        safeRelease (attr);
        if (FAILED (hr) || sink == nullptr) { error = "Cannot write " + f.getFullPathName(); return false; }

        // video: H.264 out, RGB32 in
        IMFMediaType* vOut = nullptr; IMFMediaType* vInT = nullptr;
        MFCreateMediaType (&vOut);
        vOut->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Video);
        vOut->SetGUID (MF_MT_SUBTYPE, MFVideoFormat_H264);
        vOut->SetUINT32 (MF_MT_AVG_BITRATE, 12000000);
        vOut->SetUINT32 (MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize (vOut, MF_MT_FRAME_SIZE, (UINT32) W, (UINT32) H);
        MFSetAttributeRatio (vOut, MF_MT_FRAME_RATE, (UINT32) FPS, 1);
        MFSetAttributeRatio (vOut, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        if (FAILED (sink->AddStream (vOut, &vStream))) { safeRelease (vOut); error = "The H.264 encoder is not available."; return false; }
        safeRelease (vOut);
        MFCreateMediaType (&vInT);
        vInT->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Video);
        vInT->SetGUID (MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        vInT->SetUINT32 (MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        vInT->SetUINT32 (MF_MT_DEFAULT_STRIDE, (UINT32) (W * 4));      // top-down rows
        MFSetAttributeSize (vInT, MF_MT_FRAME_SIZE, (UINT32) W, (UINT32) H);
        MFSetAttributeRatio (vInT, MF_MT_FRAME_RATE, (UINT32) FPS, 1);
        MFSetAttributeRatio (vInT, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        const HRESULT vh = sink->SetInputMediaType (vStream, vInT, nullptr);
        safeRelease (vInT);
        if (FAILED (vh)) { error = "The video format was refused."; return false; }

        // audio: AAC out (192 kbit/s), 16-bit PCM in (the AAC encoder takes no float)
        IMFMediaType* aOut = nullptr; IMFMediaType* aInT = nullptr;
        MFCreateMediaType (&aOut);
        aOut->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        aOut->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_AAC);
        aOut->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        aOut->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, sr);
        aOut->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, 2);
        aOut->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);
        if (FAILED (sink->AddStream (aOut, &aStream))) { safeRelease (aOut); error = "The AAC encoder is not available."; return false; }
        safeRelease (aOut);
        MFCreateMediaType (&aInT);
        aInT->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        aInT->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_PCM);
        aInT->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        aInT->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, sr);
        aInT->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, 2);
        aInT->SetUINT32 (MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
        aInT->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, sr * 4);
        const HRESULT ah = sink->SetInputMediaType (aStream, aInT, nullptr);
        safeRelease (aInT);
        if (FAILED (ah)) { error = "The audio format was refused."; return false; }

        if (FAILED (sink->BeginWriting())) { error = "The encoder did not start."; return false; }
        writing = true;
        return true;
    }

public:
    bool addFrame (const juce::Image& img, double seconds) override
    {
        if (! writing) return false;
        const LONGLONG t = (LONGLONG) std::llround (seconds * 1.0e7);   // 100 ns units
        if (t <= lastT) return false;
        const DWORD bytes = (DWORD) (W * H * 4);
        IMFMediaBuffer* buf = nullptr;
        if (FAILED (MFCreateMemoryBuffer (bytes, &buf))) return false;
        BYTE* dst = nullptr;
        buf->Lock (&dst, nullptr, nullptr);
        {
            const juce::Image::BitmapData src (img, juce::Image::BitmapData::readOnly);
            const int rows = juce::jmin (H, src.height), rowBytes = juce::jmin (W, src.width) * 4;
            for (int y = 0; y < rows; ++y) std::memcpy (dst + (size_t) y * (size_t) W * 4, src.getLinePointer (y), (size_t) rowBytes);   // ARGB = BGRA bytes = RGB32
        }
        buf->Unlock();
        buf->SetCurrentLength (bytes);
        IMFSample* s = nullptr;
        MFCreateSample (&s);
        s->AddBuffer (buf);
        s->SetSampleTime (t);
        s->SetSampleDuration ((LONGLONG) (1.0e7 / FPS));
        const HRESULT hr = sink->WriteSample (vStream, s);
        safeRelease (s); safeRelease (buf);
        if (SUCCEEDED (hr)) lastT = t;
        return SUCCEEDED (hr);
    }

    bool addAudio (const float* data, int frames, juce::int64 start) override
    {
        if (! writing || frames <= 0) return false;
        const DWORD bytes = (DWORD) frames * 4;
        IMFMediaBuffer* buf = nullptr;
        if (FAILED (MFCreateMemoryBuffer (bytes, &buf))) return false;
        BYTE* dst = nullptr;
        buf->Lock (&dst, nullptr, nullptr);
        auto* out = reinterpret_cast<int16_t*> (dst);
        for (int i = 0; i < frames * 2; ++i) out[i] = (int16_t) juce::jlimit (-32768, 32767, (int) std::lround (data[i] * 32767.0f));
        buf->Unlock();
        buf->SetCurrentLength (bytes);
        IMFSample* s = nullptr;
        MFCreateSample (&s);
        s->AddBuffer (buf);
        s->SetSampleTime ((LONGLONG) ((double) start * 1.0e7 / (double) sr));
        s->SetSampleDuration ((LONGLONG) ((double) frames * 1.0e7 / (double) sr));
        const HRESULT hr = sink->WriteSample (aStream, s);
        safeRelease (s); safeRelease (buf);
        return SUCCEEDED (hr);
    }

    bool close (juce::String& error) override
    {
        bool ok = false;
        if (writing && sink != nullptr)
        {
            ok = SUCCEEDED (sink->Finalize());
            if (! ok) error = "The video file could not be finished.";
        }
        writing = false;
        shutdown();
        return ok;
    }

private:
    void shutdown()
    {
        safeRelease (sink);
        if (mfStarted) { MFShutdown(); mfStarted = false; }
        if (coInit && GetCurrentThreadId() == coThread) CoUninitialize();   // only on the thread that initialised it
        coInit = false;
    }

    IMFSinkWriter* sink = nullptr;
    DWORD vStream = 0, aStream = 0;
    int W = 0, H = 0, FPS = 30;
    UINT32 sr = 48000;
    LONGLONG lastT = -1;
    bool writing = false, mfStarted = false, coInit = false;
    DWORD coThread = 0;
};
} // namespace

std::unique_ptr<VideoWriter> VideoWriter::create() { return std::make_unique<WinVideoWriter>(); }
} // namespace jfrec
#endif
