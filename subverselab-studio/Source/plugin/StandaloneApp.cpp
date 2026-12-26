/*  JING FANG as a desktop app: JUCE's own standalone window (StandaloneFilterWindow: MIDI inputs, the saved sound, the Options button) with one
    difference, the way to the sound card is SoundCard.h and not JUCE's holder (22 Dec 2026, the same way as FARABI's desktop app). */
#include <JuceHeader.h>

#if JucePlugin_Build_Standalone && JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP

#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include "SoundCard.h"

namespace jf
{
class StandaloneApp final : public juce::JUCEApplication
{
public:
    StandaloneApp()
    {
        juce::PropertiesFile::Options options;
        options.applicationName     = juce::CharPointer_UTF8 (JucePlugin_Name);
        options.filenameSuffix      = ".settings";
        options.osxLibrarySubFolder = "Application Support";
        options.folderName          = "";
        appProperties.setStorageParameters (options);            // the same settings file as JUCE's own standalone app: 1.4.0's settings go on
    }

    const juce::String getApplicationName() override           { return juce::CharPointer_UTF8 (JucePlugin_Name); }
    const juce::String getApplicationVersion() override        { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override                 { return true; }
    void anotherInstanceStarted (const juce::String&) override {}

    void initialise (const juce::String&) override
    {
        if (juce::Desktop::getInstance().getDisplays().displays.isEmpty())
        {
            pluginHolder = createPluginHolder();
            return;
        }
        mainWindow = std::make_unique<juce::StandaloneFilterWindow> (getApplicationName(),
                         juce::LookAndFeel::getDefaultLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId),
                         createPluginHolder());
        mainWindow->setVisible (true);
    }

    void shutdown() override
    {
        soundCard = nullptr;                                     // both hang on the holder's device manager
        quiet = nullptr;
        pluginHolder = nullptr;
        mainWindow = nullptr;
        appProperties.saveIfNeeded();
    }

    void systemRequestedQuit() override
    {
        if (pluginHolder != nullptr) pluginHolder->savePluginState();
        if (mainWindow != nullptr)   mainWindow->pluginHolder->savePluginState();
        if (juce::ModalComponentManager::getInstance()->cancelAllModalComponents())
            juce::Timer::callAfterDelay (100, [] { if (auto* app = juce::JUCEApplicationBase::getInstance()) app->systemRequestedQuit(); });
        else
            quit();
    }

private:
    std::unique_ptr<juce::StandalonePluginHolder> createPluginHolder()
    {
        // JUCE's holder is made without a channel and without the settings, so that it opens no sound card by itself; then it gets both back
        const juce::StandalonePluginHolder::PluginInOuts noChannels { 0, 0 };
        auto holder = std::make_unique<juce::StandalonePluginHolder> (nullptr, false, juce::String{}, nullptr,
                                                                      juce::Array<juce::StandalonePluginHolder::PluginInOuts> (&noChannels, 1), false);
        auto* settings = appProperties.getUserSettings();
        holder->channelConfiguration.clear();
        holder->settings.setNonOwned (settings);
        holder->reloadPluginState();
        quiet = std::make_unique<QuietCallback> (holder->deviceManager, *(juce::AudioIODeviceCallback*) holder.get());   // the holder is its own callback, privately
        soundCard = std::make_unique<SoundCard> (holder->deviceManager);
        soundCard->open (settings->getXmlValue ("audioSetup").get());
        return holder;
    }

    juce::ApplicationProperties appProperties;
    std::unique_ptr<juce::StandaloneFilterWindow> mainWindow;
    std::unique_ptr<juce::StandalonePluginHolder> pluginHolder;
    std::unique_ptr<QuietCallback> quiet;
    std::unique_ptr<SoundCard> soundCard;
};
} // namespace jf

juce::JUCEApplicationBase* juce_CreateApplication();
juce::JUCEApplicationBase* juce_CreateApplication() { return new jf::StandaloneApp(); }

#endif
