// refshot: loads an installed YANKI (VST3/AU) the way a DAW does, opens its editor in an
// off-screen window and writes the editor's pixels to PNG (NSView cache, no screen permission).
// Also dumps every parameter (name, default, text at 0/0.5/1, steps).
//   refshot <plugin path> <out dir> [scale]  ; param sets: out/params.txt, out/default.png
#include <JuceHeader.h>
#import <AppKit/AppKit.h>

static bool savePNG (NSView* v, const juce::File& f)
{
    [v layoutSubtreeIfNeeded]; [v displayIfNeeded];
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
    // optional: name=normalised value
    for (int i = 3; i < argc; ++i)
    {
        juce::String a (argv[i]); auto n = a.upToFirstOccurrenceOf ("=", false, false); auto v = a.fromFirstOccurrenceOf ("=", false, false).getFloatValue();
        for (auto* p : inst->getParameters()) if (p->getName (64) == n) p->setValueNotifyingHost (v);
    }
    std::cerr << "creating editor" << std::endl;
    std::unique_ptr<juce::AudioProcessorEditor> ed (inst->createEditorIfNeeded());
    if (! ed) { std::cerr << "no editor\n"; return 4; }
    juce::DocumentWindow w ("ref", juce::Colours::black, 0, false);
    w.setUsingNativeTitleBar (false); w.setTitleBarHeight (0);
    w.setContentNonOwned (ed.get(), true);
    w.setTopLeftPosition (-5000, -5000); w.setVisible (true);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (1500);
    std::cout << "editor " << ed->getWidth() << "x" << ed->getHeight() << std::endl;
    // find the plugin NSView inside our window
    NSView* content = (NSView*) w.getPeer()->getNativeHandle();
    juce::String name = argc > 3 ? "set" : "default";
    bool ok = savePNG (content, out.getChildFile (name + ".png"));
    std::cout << (ok ? "saved " : "FAILED ") << out.getChildFile (name + ".png").getFullPathName() << std::endl;
    w.setVisible (false); w.clearContentComponent(); ed.reset(); inst.reset();
    return ok ? 0 : 5;
}
