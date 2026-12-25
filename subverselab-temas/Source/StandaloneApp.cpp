/*  TEMAS as a desktop app. The same window as JUCE's own standalone
    (StandaloneFilterWindow: MIDI inputs, saved state, window position); the sound card is opened by SoundCard.h, not by JUCE's holder.
    Two changes on macOS:
    - the window uses the native macOS title bar (traffic lights), not JUCE's drawn bar;
    - the drawn "Options" button is gone; its four items live in the macOS menu bar: Audio/MIDI Settings... in the TEMAS
      (application) menu, Save / Load / Reset state in File.
    Windows and the plug-in window (the host's) are unchanged: Windows keeps JUCE's bar with its Options button. */
#include <JuceHeader.h>

#if JucePlugin_Build_Standalone && JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP

#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include "SoundCard.h"

namespace temas_app
{
#if JUCE_MAC
/** The macOS menu bar: the old Options items, each running the window's own handler. */
class AppMenu : public juce::MenuBarModel
{
public:
    explicit AppMenu (std::function<juce::StandaloneFilterWindow*()> windowFn) : window (std::move (windowFn)) {}

    /** The TEMAS (application) menu's own items, above Quit. */
    juce::PopupMenu appleMenuItems()
    {
        juce::PopupMenu m;
        m.addItem ("Audio/MIDI Settings...", [this] { run (1); });
        return m;
    }

    juce::StringArray getMenuBarNames() override { return { "File" }; }
    juce::PopupMenu getMenuForIndex (int index, const juce::String&) override
    {
        juce::PopupMenu m;
        if (index == 0)
        {
            m.addItem ("Save current state...", [this] { run (2); });
            m.addItem ("Load a saved state...", [this] { run (3); });
            m.addSeparator();
            m.addItem ("Reset to default state", [this] { run (4); });
        }
        return m;
    }
    void menuItemSelected (int, int) override {}

private:
    void run (int item) { if (auto* w = window()) w->handleMenuResult (item); }   // 1..4: JUCE's own Options numbering
    std::function<juce::StandaloneFilterWindow*()> window;
};
#endif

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
        appProperties.setStorageParameters (options);            // the same settings file as JUCE's own standalone app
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
       #if JUCE_MAC
        useNativeBar (*mainWindow);
        menu = std::make_unique<AppMenu> ([this] { return mainWindow.get(); });
        auto apple = menu->appleMenuItems();
        juce::MenuBarModel::setMacMainMenu (menu.get(), &apple);
       #endif
        mainWindow->setVisible (true);
    }

    void shutdown() override
    {
       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (nullptr);
        menu = nullptr;
       #endif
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

   #if JUCE_MAC
    /** The native title bar; the drawn Options button (a child of the window) is hidden, its items are in the menu bar.
        The window keeps the panel's size and stays inside the screen's usable area (menu bar and Dock excluded). */
    static void useNativeBar (juce::StandaloneFilterWindow& w)
    {
        auto* content = w.getContentComponent();
        const auto panel = content != nullptr ? content->getBounds() : juce::Rectangle<int>();   // the panel's own size, before the switch
        w.setUsingNativeTitleBar (true);
        for (auto* c : w.getChildren())
            if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getButtonText() == "Options")
                b->setVisible (false);
        if (content != nullptr && ! panel.isEmpty())
        {
            // without this the drawn bar's height is handed to the panel, which then scales up to fill it
            const auto area = juce::Desktop::getInstance().getDisplays().getDisplayForRect (w.getScreenBounds())->userBounds.toNearestInt();
            auto r = w.getBounds().withSize (panel.getWidth(), panel.getHeight());
            if (auto* peer = w.getPeer())
            {
                const auto frame = peer->getFrameSize();               // the native title bar sits outside the content
                r = r.withY (juce::jmax (r.getY(), area.getY() + frame.getTop()));
                r = r.withY (juce::jmin (r.getY(), juce::jmax (area.getY() + frame.getTop(), area.getBottom() - r.getHeight())));
            }
            r = r.withX (juce::jlimit (area.getX(), juce::jmax (area.getX(), area.getRight() - r.getWidth()), r.getX()));
            w.setBounds (r);
        }
    }
    std::unique_ptr<AppMenu> menu;
   #endif

    juce::ApplicationProperties appProperties;
    std::unique_ptr<juce::StandaloneFilterWindow> mainWindow;
    std::unique_ptr<juce::StandalonePluginHolder> pluginHolder;
    std::unique_ptr<QuietCallback> quiet;
    std::unique_ptr<SoundCard> soundCard;
};
} // namespace temas_app

juce::JUCEApplicationBase* juce_CreateApplication();
juce::JUCEApplicationBase* juce_CreateApplication() { return new temas_app::StandaloneApp(); }

#endif
