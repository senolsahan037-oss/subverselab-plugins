// refshot: loads an installed YANKI (VST3/AU) the way a DAW does, opens its editor in an
// off-screen window and writes the editor's pixels to PNG (NSView cache, no screen permission).
// Also dumps every parameter (name, default, text at 0/0.5/1, steps).
//   refshot <plugin path> <out dir> [scale]  ; param sets: out/params.txt, out/default.png
#include <JuceHeader.h>
#import <AppKit/AppKit.h>

static bool savePNG (NSView* v, const juce::File& f)
{
    std::cerr << "save: " << v.bounds.size.width << "x" << v.bounds.size.height << std::endl;
    NSBitmapImageRep* rep = [v bitmapImageRepForCachingDisplayInRect: v.bounds];
    [v cacheDisplayInRect: v.bounds toBitmapImageRep: rep];
    NSData* d = [rep representationUsingType: NSBitmapImageFileTypePNG properties: @{}];
    return [d writeToFile: [NSString stringWithUTF8String: f.getFullPathName().toRawUTF8()] atomically: YES];
}

int main (int argc, char** argv)
{
    if (argc < 3) { std::cerr << "usage: refshot <plugin> <outdir> [set name=value ...]\n"; return 1; }
    juce::ScopedJuceInitialiser_GUI gui;
    juce::AudioPluginFormatManager fm; fm.addFormat (new juce::VST3PluginFormat()); fm.addFormat (new juce::AudioUnitPluginFormat());
    juce::OwnedArray<juce::PluginDescription> ds; juce::String path (argv[1]);
    for (auto* f : fm.getFormats()) if (f->fileMightContainThisPluginType (path)) f->findAllTypesForFile (ds, path);
    if (ds.isEmpty()) { std::cerr << "no plugin in " << path << "\n"; return 2; }
    juce::String err; auto inst = fm.createPluginInstance (*ds[0], 48000.0, 512, err);
    if (! inst) { std::cerr << err << "\n"; return 3; }
    inst->prepareToPlay (48000.0, 512);
    juce::File out (argv[2]); out.createDirectory();
    juce::String ptxt;
    for (auto* p : inst->getParameters())
    {
        ptxt << p->getParameterIndex() << "\t" << p->getName (64) << "\tdef=" << p->getDefaultValue() << "\tsteps=" << p->getNumSteps()
             << "\t0:" << p->getText (0.0f, 32) << "\t0.5:" << p->getText (0.5f, 32) << "\t1:" << p->getText (1.0f, 32)
             << "\tnow:" << p->getCurrentValueAsText() << "\n";
    }
    out.getChildFile ("params.txt").replaceWithText (ptxt);
    // optional: --name N, --render in.wav (writes <outdir>/<N>.wav, no editor), name=normalised value
    juce::String name = "default", renderIn, feedIn; int program = -1; double feedSec = 0.0;
    std::vector<std::pair<juce::String, juce::Point<float>>> actions;   // click / hover / dclick at editor coordinates
    for (int i = 3; i < argc; ++i)
    {
        juce::String a (argv[i]);
        if (a == "--name" && i + 1 < argc) { name = argv[++i]; continue; }
        if (a == "--render" && i + 1 < argc) { renderIn = argv[++i]; continue; }
        if (a == "--program" && i + 1 < argc) { program = juce::String (argv[++i]).getIntValue(); continue; }
        if (a == "--feed" && i + 2 < argc) { feedIn = argv[++i]; feedSec = juce::String (argv[++i]).getDoubleValue(); continue; }
        if ((a == "--click" || a == "--hover" || a == "--dclick") && i + 1 < argc)
        {
            juce::String xy (argv[++i]);
            actions.push_back ({ a.substring (2), { xy.upToFirstOccurrenceOf (",", false, false).getFloatValue(), xy.fromFirstOccurrenceOf (",", false, false).getFloatValue() } });
            continue;
        } auto n = a.upToFirstOccurrenceOf ("=", false, false); auto v = a.fromFirstOccurrenceOf ("=", false, false).getFloatValue();
        for (auto* p : inst->getParameters()) if (p->getName (64) == n) p->setValueNotifyingHost (v);
    }
    if (renderIn.isNotEmpty())
    {
        juce::AudioFormatManager afm; afm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd (afm.createReaderFor (juce::File (renderIn)));
        if (! rd) { std::cerr << "cannot read " << renderIn << std::endl; return 6; }
        const int len = (int) rd->lengthInSamples + (int) (rd->sampleRate * 4.0);   // 4 s tail
        juce::AudioBuffer<float> in (2, len); in.clear(); rd->read (&in, 0, (int) rd->lengthInSamples, 0, true, true);
        inst->releaseResources(); inst->setPlayConfigDetails (2, 2, rd->sampleRate, 512); inst->prepareToPlay (rd->sampleRate, 512);
        juce::MidiBuffer midi;
        for (int pos = 0; pos < len; pos += 512)
        {
            const int n = juce::jmin (512, len - pos);
            juce::AudioBuffer<float> blk (in.getArrayOfWritePointers(), 2, pos, n);
            inst->processBlock (blk, midi);
        }
        juce::WavAudioFormat wf; auto of = out.getChildFile (name + ".wav"); of.deleteFile();
        std::unique_ptr<juce::AudioFormatWriter> wr (wf.createWriterFor (new juce::FileOutputStream (of), rd->sampleRate, 2, 24, {}, 0));
        wr->writeFromAudioSampleBuffer (in, 0, len); wr.reset();
        std::cout << "rendered " << of.getFullPathName() << std::endl;
        return 0;
    }
    if (program >= 0) { std::cerr << "programs " << inst->getNumPrograms() << std::endl; inst->setCurrentProgram (program); }
    auto feed = [&] (double seconds)
    {
        if (feedIn.isEmpty() || seconds <= 0.0) return;
        juce::AudioFormatManager afm; afm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd (afm.createReaderFor (juce::File (feedIn)));
        if (! rd) return;
        const int len = (int) (rd->sampleRate * seconds);
        juce::AudioBuffer<float> in (2, len); in.clear(); rd->read (&in, 0, juce::jmin (len, (int) rd->lengthInSamples), 0, true, true);
        juce::MidiBuffer midi;
        for (int pos = 0; pos + 512 <= len; pos += 512) { juce::AudioBuffer<float> blk (in.getArrayOfWritePointers(), 2, pos, 512); inst->processBlock (blk, midi); }
    };
    feed (feedSec);
    std::cerr << "creating editor" << std::endl;
    std::unique_ptr<juce::AudioProcessorEditor> ed (inst->createEditorIfNeeded());
    if (! ed) { std::cerr << "no editor\n"; return 4; }
    juce::DocumentWindow w ("ref", juce::Colours::black, 0, true);
    w.setUsingNativeTitleBar (false); w.setTitleBarHeight (0);
    w.setContentNonOwned (ed.get(), true);
    w.setTopLeftPosition (-5000, -5000); w.setVisible (true);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (1500);
    std::cout << "editor " << ed->getWidth() << "x" << ed->getHeight() << std::endl;
    // find the plugin NSView inside our window
    auto* peer = w.getPeer();
    if (peer != nullptr && ! actions.empty())
    {
        NSView* root = (NSView*) peer->getNativeHandle();
        NSWindow* win = [root window];
        for (auto& [kind, pt] : actions)
        {
            // editor coordinates (top-left origin) -> window base coordinates (bottom-left origin)
            const NSPoint wp = NSMakePoint (pt.x, root.bounds.size.height - pt.y);
            NSView* target = [root hitTest: wp]; if (target == nil) target = root;
            auto ev = [&] (NSEventType t, int clicks) { return [NSEvent mouseEventWithType: t location: wp modifierFlags: 0 timestamp: [[NSProcessInfo processInfo] systemUptime]
                                                                 windowNumber: [win windowNumber] context: nil eventNumber: 0 clickCount: clicks pressure: 1.0f]; };
            if (kind == "hover") { [target mouseMoved: ev (NSEventTypeMouseMoved, 0)]; }
            else
            {
                const int n = kind == "dclick" ? 2 : 1;
                for (int c = 1; c <= n; ++c) { [target mouseDown: ev (NSEventTypeLeftMouseDown, c)]; [target mouseUp: ev (NSEventTypeLeftMouseUp, c)]; }
            }
            juce::MessageManager::getInstance()->runDispatchLoopUntil (400);
            std::cerr << kind << " " << pt.x << "," << pt.y << " -> " << [[target className] UTF8String] << std::endl;
        }
        juce::MessageManager::getInstance()->runDispatchLoopUntil (600);
    } std::cerr << "peer " << (peer != nullptr) << std::endl;
    NSView* content = peer ? (NSView*) peer->getNativeHandle() : nil;
    bool ok = savePNG (content, out.getChildFile (name + ".png"));
    std::cout << (ok ? "saved " : "FAILED ") << out.getChildFile (name + ".png").getFullPathName() << std::endl;
    w.setVisible (false); w.clearContentComponent(); ed.reset(); inst.reset();
    return ok ? 0 : 5;
}
