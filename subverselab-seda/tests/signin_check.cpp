/*  The licence of SEDA 2.0 (Source/SvlSignIn.h) in the real processor and the real panel, against the site's own api/trialGrant.js on this computer.
        signin_check <picture folder> <path of signin_mock.mjs> <path of AHENK's GrantKey.h>
    Own folders, own key, own clock: neither the owner's Library nor subverselab.com is touched. */
#include "../Source/PluginEditor.h"
#include <cstdio>
using SignIn = svl::signin::SignIn; using State = SignIn::State; using Phase = SignIn::Phase;
namespace
{
int passed = 0, failed = 0;
void check (bool ok, const juce::String& what) { ++(ok ? passed : failed); std::printf ("[%s] %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8()); std::fflush (stdout); }
constexpr int kPort = 18497; const juce::String kBase ("http://127.0.0.1:" + juce::String (kPort));
juce::File root; juce::String key; juce::int64 shift = 0; const juce::String kMachine ("svl-machine:0123456789abcdef0123456789abcdef");

juce::var get (const juce::String& q) { return juce::JSON::parse (juce::URL (kBase + q).readEntireTextStream()); }
SignIn::Config config (const juce::String& folder, bool net = true)
{
    SignIn::Config c; c.product = "seda"; c.apiBase = kBase + "/api/"; c.publicKey = key; c.machine = kMachine; c.folder = root.getChildFile (folder); c.network = net;
    c.clock = [] { return juce::Time::currentTimeMillis() + shift; };
    return c;
}
void days (double d) { shift = (juce::int64) (d * svl::signin::kDay); get ("/mock/set?shift=" + juce::String (shift)); }
template <typename F> bool until (F f, int ms = 8000) { for (int i = 0; i < ms / 20; ++i) { if (f()) return true; juce::Thread::sleep (20); } return f(); }

/** Half a second of tone: true if SEDA changed it, false if the output is the input bit for bit. */
bool works (SedaAudioProcessor& p)
{
    juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m; bool changed = false;
    for (int n = 0; n < 48; ++n)
    {
        for (int i = 0; i < 512; ++i) for (int c = 0; c < 2; ++c) b.setSample (c, i, 0.3f * std::sin (0.031f * (float) (n * 512 + i)));
        const juce::AudioBuffer<float> in (b);
        p.processBlock (b, m);
        for (int c = 0; c < 2; ++c) changed = changed || std::memcmp (b.getReadPointer (c), in.getReadPointer (c), 512 * sizeof (float)) != 0;
    }
    return changed;
}
std::unique_ptr<SedaAudioProcessor> make() { auto p = std::make_unique<SedaAudioProcessor>(); p->setPlayConfigDetails (2, 2, 48000.0, 512); p->prepareToPlay (48000.0, 512); return p; }
void picture (SedaEditor& e, const juce::File& dir, const juce::String& name)
{
    for (int i = 0; i < 20; ++i) e.tickForSnapshot();
    for (float k : { 1.0f, 0.6f })
    {
        const auto f = dir.getChildFile (name + (k < 1.0f ? "_60" : "") + ".png"); f.deleteFile();
        juce::FileOutputStream o (f); juce::PNGImageFormat().writeImageToStream (e.createComponentSnapshot (e.getLocalBounds(), true, k), o);
    }
}
}

int main (int argc, char** argv)
{
    if (argc < 4) return 2;
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File out (argv[1]); out.createDirectory();
    root = juce::File::createTempFile ("signin"); root.createDirectory();
    juce::ChildProcess mock; mock.start (juce::StringArray { "node", argv[2], juce::String (kPort), root.getFullPathName() });
    if (! until ([] { return root.getChildFile ("ready").existsAsFile(); })) { std::printf ("[FAIL] the mock did not start\n"); return 1; }
    key = root.getChildFile ("key.txt").loadFileAsString();
    check (juce::File (argv[3]).loadFileAsString().contains ("\"" + juce::String (svl::signin::grantPublicKey()) + "\""), "the key in the plug-in is the one AHENK checks with");
    juce::String folder; bool net = true;
    SignIn::testConfig() = [&] { return config (folder, net); };

    {   // a buyer of 1.0.0 opens 2.0 for the first time, without a network
        folder = "buyer"; net = false;
        auto p = make(); SedaEditor e (*p);
        check (p->signIn->state() == State::grace && works (*p), "first start, no network: everything works");
        check (e.footKey ("SIGN IN")->isVisible() && ! e.signInCard().isVisible(), "the panel shows the SIGN IN key and no card");
        picture (e, out, "signin_grace");
        e.footKey ("SIGN IN")->press(); check (e.signInCard().isVisible(), "SIGN IN opens the card"); picture (e, out, "signin_card_grace");
        e.signInCard().press (0);
        check (p->signIn->progress().phase == Phase::failed && works (*p), "sign-in without a network: a message, SEDA still works"); picture (e, out, "signin_card_no_network");
        check (e.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)) && ! e.signInCard().isVisible(), "Esc closes the card");
        days (29.5); check (make()->isOpen(), "day 30: a new SEDA is open");
        days (31); auto later = make();
        check (works (*p), "day 32: the SEDA that was open goes on working");
        later.reset();
    }
    juce::MemoryBlock saved;
    {   // the grace is over
        auto p = make(); SedaEditor e (*p);
        check (p->signIn->state() == State::closed && ! works (*p), "after the grace a new SEDA passes the sound through bit for bit");
        check (e.signInCard().isVisible(), "the card stands on the panel"); picture (e, out, "signin_card_closed");
        p->apvts.getParameter ("feedback")->setValueNotifyingHost (0.77f); p->getStateInformation (saved);
        auto q = make(); q->setStateInformation (saved.getData(), (int) saved.getSize());
        check (std::abs (q->apvts.getParameter ("feedback")->getValue() - 0.77f) < 0.01f, "closed: a project keeps its settings");
    }
    {   // signing in
        net = true; days (31); get ("/mock/set?owned=0");
        auto p = make(); SedaEditor e (*p); juce::StringArray opened; e.signInCard().openUrl = [&] (const juce::String& u) { opened.add (u); };
        e.signInCard().press (0);
        check (until ([&] { return p->signIn->progress().phase == Phase::waiting; }), "SIGN IN WITH SUBVERSELAB: a code comes");
        const auto pr = p->signIn->progress(); picture (e, out, "signin_card_code");
        check (opened.size() == 1 && opened[0] == "https://subverselab.com/activate?code=" + pr.code, "the browser is opened once, at subverselab.com with that code");
        check (until ([] { return get ("/mock/state")["answer"].toString() == "not owned"; }) && p->signIn->state() == State::closed, "an account without SEDA: the site says not owned, SEDA stays as it was");
        get ("/mock/set?owned=1");
        check (until ([&] { return p->signIn->progress().phase == Phase::done; }) && p->signIn->state() == State::owned, "the account that bought SEDA: signed in");
        check (works (*p), "the same SEDA works at once, no restart");
        picture (e, out, "signin_card_done"); e.signInCard().press (1); picture (e, out, "signin_owned");
        check (! e.footKey ("CIRCUIT")->getBounds().isEmpty() && ! e.signInCard().isVisible(), "CLOSE closes the card");
        bool shown = false; for (auto* c : e.getChildren()) if (auto* k = dynamic_cast<sedaui::FootKey*> (c)) shown = shown || (k->isVisible() && k->text() == "SIGN IN");
        check (! shown, "signed in: no SIGN IN key on the panel");
        const auto seen = get ("/mock/state"); check (seen["product"].toString() == "seda" && (int) seen["trial"] == 0, "the site was asked for seda, never for a trial");
    }
    {   // offline for 45 days, then not
        net = false; days (31 + 44.9); check (works (*make()), "44.9 days without a network: works");
        days (31 + 45.1); check (! make()->isOpen(), "45.1 days without a network: asks for the sign-in again");
        net = true; get ("/mock/set?down=1"); { auto p = make(); juce::Thread::sleep (400); check (root.getChildFile ("buyer/owned.json").existsAsFile() && p->signIn->grantIssued() != 0, "the site is down: the grant is kept"); }
        get ("/mock/set?down=0"); { auto p = make(); check (until ([&] { return p->isOpen(); }) && p->signIn->state() == State::owned, "the network is back: renewed by itself, nobody signs in"); }
        days (31 + 45.1 + 4); const int before = (int) get ("/mock/state")["refresh"];
        { auto p = make(); const auto was = p->signIn->grantIssued(); check (until ([&] { return p->signIn->grantIssued() > was || (int) get ("/mock/state")["refresh"] > before; }) && works (*p), "after 3 days the grant is renewed in the background"); juce::Thread::sleep (200); }
        days (31 + 45.1 + 5); const int n = (int) get ("/mock/state")["refresh"]; { auto p = make(); juce::Thread::sleep (400); } check ((int) get ("/mock/state")["refresh"] == n, "a day later the site is not asked");
    }
    {   // edited files
        const auto good = root.getChildFile ("buyer/owned.json").loadFileAsString(); net = false;
        auto open = [&] (const juce::String& text, std::function<void (SignIn::Config&)> change = {})
        { auto c = config ("edited", false); if (change) change (c); c.folder.createDirectory(); c.folder.getChildFile ("firstrun.txt").replaceWithText ("1000"); c.folder.getChildFile ("owned.json").replaceWithText (text); return SignIn (c).isOpen(); };
        check (open (good), "the grant file on its own opens (control)");
        check (! open (good.replace ("\\\"ends\\\":1", "\\\"ends\\\":9")) && good.contains ("\\\"ends\\\":1"), "an edited end date does not");
        check (! open (good, [] (SignIn::Config& c) { c.machine = "svl-machine:ffffffffffffffffffffffffffffffff"; }), "nor the file of another computer");
        check (! open (good, [] (SignIn::Config& c) { c.product = "ahenk"; }), "nor the grant of another product");
        check (! open (good, [] (SignIn::Config& c) { c.publicKey = svl::signin::grantPublicKey(); }), "nor a grant signed with another key");
        check (! open ("rubbish"), "nor rubbish");
    }
    {   // refund, cancel, unloading in the middle of a request
        net = true; days (31 + 45.1 + 9); get ("/mock/set?owned=0");
        { auto p = make(); check (p->isOpen() && until ([&] { return p->signIn->state() == State::closed; }) && works (*p), "refunded: the grant goes, the open SEDA works until it is unloaded"); }
        check (! make()->isOpen(), "the next one is closed");
        get ("/mock/set?approve=0"); auto p = make(); p->signIn->start(); until ([&] { return p->signIn->progress().phase == Phase::waiting; }); p->signIn->cancel();
        juce::Thread::sleep (1500); check (p->signIn->progress().phase == Phase::idle, "CANCEL stops the sign-in");
        get ("/mock/set?hang=1"); p->signIn->start(); juce::Thread::sleep (300);
        const auto t = juce::Time::getMillisecondCounterHiRes(); p.reset(); const auto ms = juce::Time::getMillisecondCounterHiRes() - t;
        check (ms < 1000.0, "unloaded while the site does not answer: " + juce::String (ms, 0) + " ms"); get ("/mock/set?hang=0");
    }
    mock.kill(); SignIn::testConfig() = nullptr; root.deleteRecursively();
    std::printf ("signin_check: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
