#pragma once
#include <JuceHeader.h>

/*  The desktop app's sound card (22 Dec 2026, from FARABI the same day; owner there: "niye bundan vinyl sesi geliyor").
    JUCE 9.0.1 opens a card nobody chose settings for at the values nearest to 0: its lowest rate and its smallest block, 16 samples on this
    Mac (0.36 ms), and whatever else the computer does then tears holes in the sound. It does so on every start until something is picked in
    Options > Audio/MIDI Settings, when the saved card is not plugged in, and when the card in use is pulled out. So the app opens the card itself:
    - a card nobody chose settings for keeps the rate it has (that rate counts for every program on the computer) and gets blocks of 512;
    - what is picked in Audio/MIDI Settings stays as picked, small blocks too;
    - a saved card that is not plugged in today stays the saved one, for the next start.
    In a music program the card is the program's. From subverselab-daw/Source/SoundOutput.h; checked with invented cards in
    tests/plugin_check.cpp, section 14. */
namespace jf
{
class SoundCard : private juce::ChangeListener
{
public:
    static constexpr int block = 512;

    explicit SoundCard (juce::AudioDeviceManager& m) : manager (m) { manager.addChangeListener (this); }
    ~SoundCard() override                                          { manager.removeChangeListener (this); }

    /** saved: the app's own "audioSetup", null on the first start. Its MIDI inputs are opened too. */
    void open (const juce::XmlElement* saved)
    {
        if (saved != nullptr) manager.initialise (0, 2, saved, false);
        if (manager.getCurrentAudioDevice() == nullptr) openDefault (0.0);
        note();
    }

private:
    void openDefault (double rateWanted)                               // 0: the rate the card has now
    {
        juce::AudioDeviceManager::AudioDeviceSetup want;
        want.bufferSize = block;
        manager.getAvailableDeviceTypes();                             // looks for the cards if nobody has yet
        if (auto* type = manager.getCurrentDeviceTypeObject())
        {
            want.outputDeviceName = type->getDeviceNames (false)[type->getDefaultDeviceIndex (false)];
            if (rateWanted <= 0.0)
                if (const std::unique_ptr<juce::AudioIODevice> d { type->createDevice (want.outputDeviceName, {}) }) rateWanted = d->getCurrentSampleRate();
        }
        want.sampleRate = rateWanted > 0.0 ? rateWanted : 48000.0;
        manager.initialise (0, 2, nullptr, true, {}, &want);
    }

    void note()
    {
        auto* d = manager.getCurrentAudioDevice();
        last = d != nullptr ? d->getName() : juce::String();
        if (d != nullptr) rate = d->getCurrentSampleRate();
    }

    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        auto* d = manager.getCurrentAudioDevice();
        const auto name = d != nullptr ? d->getName() : juce::String();
        const auto chosen = manager.createStateXml();
        // another card than a moment ago and nobody picked it: the one in use is gone, and JUCE went on to the next one (or to none)
        if (name != last && (chosen == nullptr || chosen->getStringAttribute ("audioOutputDeviceName") != name)) openDefault (rate);
        note();
    }

    juce::AudioDeviceManager& manager;
    juce::String last;                                                 // the card in use, as far as this class knows
    double rate = 48000.0;
};

/*  The way from the card to JUCE's player. In every block, on the audio thread, the player asks the card twice for its "workgroup"; on macOS that is a question to
    the system, and it waits as long as macOS is busy loading a part of itself: 50 to 65 ms in every second start of the app (22 Dec 2026), a hole in the sound when something plays.
    JING FANG has no use for the answer, so the player gets a card that passes on everything else and does not ask. */
class QuietCallback final : public juce::AudioIODeviceCallback
{
public:
    /** takes the place of `callback` at the manager and hands it every call */
    QuietCallback (juce::AudioDeviceManager& m, juce::AudioIODeviceCallback& callback) : manager (m), inner (callback)
    {
        manager.removeAudioCallback (&inner);
        manager.addAudioCallback (this);
    }
    ~QuietCallback() override { manager.removeAudioCallback (this); }

    void audioDeviceIOCallbackWithContext (const float* const* in, int ins, float* const* out, int outs, int n, const juce::AudioIODeviceCallbackContext& context) override
    {
        inner.audioDeviceIOCallbackWithContext (in, ins, out, outs, n, context);
    }
    void audioDeviceAboutToStart (juce::AudioIODevice* d) override { card.real = d; inner.audioDeviceAboutToStart (&card); }
    void audioDeviceStopped() override                             { inner.audioDeviceStopped(); }
    void audioDeviceError (const juce::String& e) override         { inner.audioDeviceError (e); }

private:
    struct Card final : juce::AudioIODevice                           // getWorkgroup() is JUCE's default: none
    {
        Card() : juce::AudioIODevice ({}, {}) {}
        juce::StringArray getOutputChannelNames() override             { return real->getOutputChannelNames(); }
        juce::StringArray getInputChannelNames() override              { return real->getInputChannelNames(); }
        juce::Array<double> getAvailableSampleRates() override         { return real->getAvailableSampleRates(); }
        juce::Array<int> getAvailableBufferSizes() override            { return real->getAvailableBufferSizes(); }
        int getDefaultBufferSize() override                            { return real->getDefaultBufferSize(); }
        juce::String open (const juce::BigInteger& in, const juce::BigInteger& out, double r, int b) override { return real->open (in, out, r, b); }
        void close() override                                          { real->close(); }
        bool isOpen() override                                         { return real->isOpen(); }
        void start (juce::AudioIODeviceCallback* c) override           { real->start (c); }
        void stop() override                                           { real->stop(); }
        bool isPlaying() override                                      { return real->isPlaying(); }
        juce::String getLastError() override                           { return real->getLastError(); }
        int getCurrentBufferSizeSamples() override                     { return real->getCurrentBufferSizeSamples(); }
        double getCurrentSampleRate() override                         { return real->getCurrentSampleRate(); }
        int getCurrentBitDepth() override                              { return real->getCurrentBitDepth(); }
        juce::BigInteger getActiveOutputChannels() const override      { return real->getActiveOutputChannels(); }
        juce::BigInteger getActiveInputChannels() const override       { return real->getActiveInputChannels(); }
        int getOutputLatencyInSamples() override                       { return real->getOutputLatencyInSamples(); }
        int getInputLatencyInSamples() override                        { return real->getInputLatencyInSamples(); }
        juce::AudioIODevice* real = nullptr;
    };

    juce::AudioDeviceManager& manager;
    juce::AudioIODeviceCallback& inner;
    Card card;
};
} // namespace jf
