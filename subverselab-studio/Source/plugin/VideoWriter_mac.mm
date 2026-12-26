// macOS VideoWriter: AVAssetWriter, H.264 + AAC in an .mp4. Compiled with ARC (CMakeLists: -fobjc-arc on this file only).
// Apple's headers first and no `using namespace juce` here: CarbonCore's Point / Component clash with JUCE's
#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#define DONT_SET_USING_JUCE_NAMESPACE 1
#include "Recorder.h"
#include <thread>

namespace jfrec
{
namespace
{
class MacVideoWriter : public VideoWriter
{
public:
    ~MacVideoWriter() override { if (afmt != nullptr) CFRelease (afmt); }

    bool open (const juce::File& f, int w, int h, int fps, double sampleRate, juce::String& error) override
    {
        W = w; H = h; sr = sampleRate;
        f.deleteFile();
        NSError* e = nil;
        NSURL* url = [NSURL fileURLWithPath: [NSString stringWithUTF8String: f.getFullPathName().toRawUTF8()]];
        writer = [[AVAssetWriter alloc] initWithURL: url fileType: AVFileTypeMPEG4 error: &e];
        if (writer == nil) { error = "Cannot write " + f.getFullPathName(); return false; }

        NSDictionary* comp = @{ AVVideoAverageBitRateKey: @(12000000), AVVideoExpectedSourceFrameRateKey: @(fps),
                                AVVideoMaxKeyFrameIntervalKey: @(fps * 2), AVVideoProfileLevelKey: AVVideoProfileLevelH264HighAutoLevel };
        NSDictionary* vset = @{ AVVideoCodecKey: AVVideoCodecTypeH264, AVVideoWidthKey: @(w), AVVideoHeightKey: @(h),
                                AVVideoCompressionPropertiesKey: comp };
        vIn = [AVAssetWriterInput assetWriterInputWithMediaType: AVMediaTypeVideo outputSettings: vset];
        vIn.expectsMediaDataInRealTime = YES;
        NSDictionary* pba = @{ (NSString*) kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA),
                               (NSString*) kCVPixelBufferWidthKey: @(w), (NSString*) kCVPixelBufferHeightKey: @(h) };
        adaptor = [AVAssetWriterInputPixelBufferAdaptor assetWriterInputPixelBufferAdaptorWithAssetWriterInput: vIn
                                                                               sourcePixelBufferAttributes: pba];
        AudioChannelLayout layout {};
        layout.mChannelLayoutTag = kAudioChannelLayoutTag_Stereo;
        NSDictionary* aset = @{ AVFormatIDKey: @(kAudioFormatMPEG4AAC), AVSampleRateKey: @(sampleRate), AVNumberOfChannelsKey: @2,
                                AVEncoderBitRateKey: @(256000),
                                AVChannelLayoutKey: [NSData dataWithBytes: &layout length: sizeof (layout)] };
        aIn = [AVAssetWriterInput assetWriterInputWithMediaType: AVMediaTypeAudio outputSettings: aset];
        aIn.expectsMediaDataInRealTime = YES;
        if (! [writer canAddInput: vIn] || ! [writer canAddInput: aIn]) { error = "The video encoder refused the format."; return false; }
        [writer addInput: vIn];
        [writer addInput: aIn];

        AudioStreamBasicDescription asbd {};
        asbd.mSampleRate = sampleRate;
        asbd.mFormatID = kAudioFormatLinearPCM;
        asbd.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
        asbd.mBytesPerPacket = 8; asbd.mFramesPerPacket = 1; asbd.mBytesPerFrame = 8;
        asbd.mChannelsPerFrame = 2; asbd.mBitsPerChannel = 32;
        if (CMAudioFormatDescriptionCreate (kCFAllocatorDefault, &asbd, sizeof (layout), &layout, 0, nullptr, nullptr, &afmt) != noErr)
        { error = "The audio format could not be set up."; return false; }

        if (! [writer startWriting])
        {
            error = writer.error != nil ? juce::String ([[writer.error localizedDescription] UTF8String]) : juce::String ("The encoder did not start.");
            return false;
        }
        [writer startSessionAtSourceTime: kCMTimeZero];
        return true;
    }

    bool addFrame (const juce::Image& img, double seconds) override
    {
        if (writer.status != AVAssetWriterStatusWriting) return false;
        const int64_t pts = (int64_t) std::llround (seconds * 90000.0);
        if (pts <= lastPts) return false;
        if (! waitReady (vIn)) return false;
        CVPixelBufferRef pb = nullptr;
        if (adaptor.pixelBufferPool == nullptr
            || CVPixelBufferPoolCreatePixelBuffer (kCFAllocatorDefault, adaptor.pixelBufferPool, &pb) != kCVReturnSuccess || pb == nullptr)
            return false;
        CVPixelBufferLockBaseAddress (pb, 0);
        auto* dst = (uint8_t*) CVPixelBufferGetBaseAddress (pb);
        const size_t dstStride = CVPixelBufferGetBytesPerRow (pb);
        {
            const juce::Image::BitmapData src (img, juce::Image::BitmapData::readOnly);
            const int rows = juce::jmin (H, src.height), bytes = juce::jmin (W, src.width) * 4;
            for (int y = 0; y < rows; ++y) std::memcpy (dst + (size_t) y * dstStride, src.getLinePointer (y), (size_t) bytes);   // JUCE ARGB = BGRA bytes
        }
        CVPixelBufferUnlockBaseAddress (pb, 0);
        const BOOL ok = [adaptor appendPixelBuffer: pb withPresentationTime: CMTimeMake (pts, 90000)];
        CVPixelBufferRelease (pb);
        if (ok) lastPts = pts;
        return ok;
    }

    bool addAudio (const float* data, int frames, juce::int64 start) override
    {
        if (writer.status != AVAssetWriterStatusWriting || frames <= 0) return false;
        const size_t bytes = (size_t) frames * 8;
        CMBlockBufferRef bb = nullptr;
        if (CMBlockBufferCreateWithMemoryBlock (kCFAllocatorDefault, nullptr, bytes, kCFAllocatorDefault, nullptr, 0, bytes,
                                                kCMBlockBufferAssureMemoryNowFlag, &bb) != kCMBlockBufferNoErr) return false;
        CMBlockBufferReplaceDataBytes (data, bb, 0, bytes);
        CMSampleBufferRef sb = nullptr;
        const OSStatus st = CMAudioSampleBufferCreateReadyWithPacketDescriptions (kCFAllocatorDefault, bb, afmt, frames,
                                                                                  CMTimeMake ((int64_t) start, (int32_t) std::lround (sr)), nullptr, &sb);
        CFRelease (bb);
        if (st != noErr || sb == nullptr) return false;
        const BOOL ok = waitReady (aIn) && [aIn appendSampleBuffer: sb];
        CFRelease (sb);
        return ok;
    }

    bool close (juce::String& error) override
    {
        if (writer == nil) return false;
        if (writer.status != AVAssetWriterStatusWriting)
        {
            error = writer.error != nil ? juce::String ([[writer.error localizedDescription] UTF8String]) : juce::String ("The encoder stopped.");
            [writer cancelWriting];
            return false;
        }
        [vIn markAsFinished];
        [aIn markAsFinished];
        dispatch_semaphore_t done = dispatch_semaphore_create (0);
        [writer finishWritingWithCompletionHandler: ^{ dispatch_semaphore_signal (done); }];
        if (dispatch_semaphore_wait (done, dispatch_time (DISPATCH_TIME_NOW, (int64_t) 15 * NSEC_PER_SEC)) != 0)
        { error = "The video file took too long to finish."; return false; }
        if (writer.status != AVAssetWriterStatusCompleted)
        {
            error = writer.error != nil ? juce::String ([[writer.error localizedDescription] UTF8String]) : juce::String ("The video file is not complete.");
            return false;
        }
        return true;
    }

private:
    static bool waitReady (AVAssetWriterInput* in)
    {
        for (int i = 0; i < 200 && ! in.readyForMoreMediaData; ++i) std::this_thread::sleep_for (std::chrono::milliseconds (1));
        return in.readyForMoreMediaData;
    }

    AVAssetWriter* writer = nil;
    AVAssetWriterInput* vIn = nil;
    AVAssetWriterInput* aIn = nil;
    AVAssetWriterInputPixelBufferAdaptor* adaptor = nil;
    CMAudioFormatDescriptionRef afmt = nullptr;
    int W = 0, H = 0;
    double sr = 48000.0;
    int64_t lastPts = -1;
};
} // namespace

std::unique_ptr<VideoWriter> VideoWriter::create() { return std::make_unique<MacVideoWriter>(); }
} // namespace jfrec
