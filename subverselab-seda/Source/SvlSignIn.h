#pragma once
// SvlSignIn: the licence of a SubverseLab plug-in, asked of subverselab.com through the owner's account. Nobody types a key.
// Contract: subverselab-plugin-common/docs/TRIAL_AND_SIGNIN.md (device flow, signed grants) and CONNECT.md "Licence" (never in the owner's way).
//
//   grace   from the first start on this computer, kGraceDays: everything works. This is also how a buyer of a version without a licence starts.
//   owned   a grant signed by the server for this product and this computer: 45 days without a network, renewed in the background after 3 days.
//   closed  the grace is over and no valid grant is here: a NEW instance passes its input through. An instance that was open stays open until it is unloaded.
//
// No network failure changes anything: only a signed grant opens, and only the server's own "not owned" takes a grant away. Network and files are on one low-priority
// thread, a request is cancelled when the plug-in is unloaded, nothing here is called back: the panel reads the state from its own timer, the audio thread one atomic.
// The public key is the one AHENK and JING FANG check with (its private half is only in Secret Manager, GRANT_SIGNING_KEY).
#include <JuceHeader.h>
#include "SvlConnect.h"

#ifndef SVL_SIGNIN
 #define SVL_SIGNIN 1    // 0: a store build that has its own licence (always open)
#endif

namespace svl::signin
{
constexpr juce::int64 kDay = 86400000;
constexpr int kGraceDays = 30;

inline const char* grantPublicKey()   // juce::RSAKey "e,n"
{
    return "10001,ea6515c45fb4cec932f2a18cbe9dd4b32c4e1036e854bdb743ad7b213cb474a58a030b3bb6ffc4bb85700277199cc825828c3d96ae4455e55c5bc5694fa6f2c305fd4ff60d6251aebe9b587e6dd61a9814e5e1c9cb53829a9af26f1a34aca3997252ed3287ecd8892b87f7fb8158091bf458629dfab843bd3f976e387fce11ddfe407831c21499fd301c643719efe134f819e8e8d306070cbf928c86d7d66dfd177ea03d9bb585867d6ebb28e1c1b55152ada6800e06f7111ac1b8ce3643d13c10111785a7d737b917b875a050b1db07895a1ffc6fd9a52a6f80ef83fcecb95d3bcb61b85e34fc0d26a58c72b3b1147c0e5d9092a1b707fa426f33861894d2a5";
}

struct Grant { bool valid = false; juce::String wire; juce::int64 issued = 0, ends = 0; };

/** The wire form {"payload":"<compact JSON>","sig":"<hex>"}: valid only as an OWNED grant for this product and this computer, signed by the server. */
inline Grant readGrant (const juce::var& wire, const juce::String& key, const juce::String& product, const juce::String& machine)
{
    Grant g;
    const auto payload = wire.getProperty ("payload", {}).toString(), sig = wire.getProperty ("sig", {}).toString();
    if (payload.isEmpty() || sig.isEmpty() || sig.length() > 1024 || ! sig.containsOnly ("0123456789abcdef")) return g;
    juce::BigInteger s, m;
    s.parseString (sig, 16);
    if (s.isZero() || ! juce::RSAKey (key).applyToValue (s)) return g;
    m.parseString (juce::SHA256 (payload.toRawUTF8(), payload.getNumBytesAsUTF8()).toHexString(), 16);
    if (m.isZero() || s != m) return g;
    const auto p = juce::JSON::parse (payload);
    if ((int) p.getProperty ("v", 0) != 1 || p.getProperty ("kind", {}).toString() != "owned" || p.getProperty ("product", {}).toString() != product
        || p.getProperty ("machine", {}).toString() != machine) return g;
    g.issued = (juce::int64) p.getProperty ("issued", 0); g.ends = (juce::int64) p.getProperty ("ends", 0);
    g.valid = g.ends > g.issued;
    auto* o = new juce::DynamicObject(); o->setProperty ("payload", payload); o->setProperty ("sig", sig);
    g.wire = juce::JSON::toString (juce::var (o), true);
    return g;
}

class SignIn : private juce::Thread
{
public:
    enum class State { owned, grace, closed };
    enum class Phase { idle, starting, waiting, done, failed };
    struct Progress { Phase phase = Phase::idle; juce::String code, url, message; };

    struct Config
    {
        juce::String product, apiBase, publicKey, machine;
        juce::File folder;
        bool network = true, alwaysOpen = false;
        std::function<juce::int64()> clock;   // empty: the system clock (ms)
    };

    static Config defaultConfig()
    {
        if (testConfig()) return testConfig()();
        const auto p = connect::product();
        Config c;
        c.product = p.slug; c.apiBase = connect::apiBase(); c.publicKey = grantPublicKey(); c.network = connect::networkAllowed();
        const auto id = juce::SystemStats::getUniqueDeviceID();
        c.machine = "svl-machine:" + juce::SHA256 (id.toRawUTF8(), id.getNumBytesAsUTF8()).toHexString().substring (0, 32);
        c.folder = connect::dataFolder (p.name).getSiblingFile ("Rights");
       #if SVL_CONNECT_OFFLINE || ! SVL_SIGNIN
        c.alwaysOpen = true;                  // test and snapshot tools; store builds
       #endif
        return c;
    }
    /** Tests only: what the next shared SignIn is made with. */
    static std::function<Config()>& testConfig() { static std::function<Config()> f; return f; }

    SignIn() : SignIn (defaultConfig()) {}
    explicit SignIn (Config c) : juce::Thread ("svl-signin"), cfg (std::move (c))
    {
        if (cfg.alwaysOpen) { open = true; return; }
        cfg.folder.createDirectory();
        const auto f = cfg.folder.getChildFile ("firstrun.txt");
        firstRun = f.loadFileAsString().trim().getLargeIntValue();
        if (firstRun <= 0 || firstRun > now() + kDay) { firstRun = now(); f.replaceWithText (juce::String (firstRun)); }
        readFile();
        startThread (juce::Thread::Priority::low);
    }
    ~SignIn() override
    {
        signalThreadShouldExit();
        cancelRequest();
        notify();
        stopThread (3000);
    }

    /** Audio thread: may an instance that has not been open yet process? */
    bool isOpen() const noexcept { return open.load (std::memory_order_relaxed); }

    State state() const
    {
        if (cfg.alwaysOpen) return State::owned;
        const juce::ScopedLock sl (lock);
        if (grant.valid && now() < grant.ends) return State::owned;
        return now() < firstRun + kGraceDays * kDay ? State::grace : State::closed;
    }
    int graceDaysLeft() const { return (int) juce::jmax ((juce::int64) 0, (firstRun + kGraceDays * kDay - now() + kDay - 1) / kDay); }

    // ---- the sign-in, from the panel (message thread)
    void start()
    {
        if (cfg.alwaysOpen) return;
        if (! cfg.network) { set ({ Phase::failed, {}, {}, "No connection to subverselab.com. Try again later." }); return; }
        set ({ Phase::starting, {}, {}, {} });
        cancelled = false; wanted = true;
        notify();
    }
    void cancel() { cancelled = true; wanted = false; set ({}); cancelRequest(); notify(); }
    Progress progress() const { const juce::ScopedLock sl (lock); return prog; }
    /** The page to open, once per sign-in (the panel opens it: a browser is started from the message thread). */
    juce::String takeUrl() { const juce::ScopedLock sl (lock); return std::exchange (urlToOpen, {}); }

    /** Keeps a grant the server sent. False: bad signature, other product or other computer; nothing changes. */
    bool adopt (const juce::var& wire)
    {
        const auto g = readGrant (wire, cfg.publicKey, cfg.product, cfg.machine);
        if (! g.valid) return false;
        { const juce::ScopedLock sl (lock); grant = g; ownedFile().replaceWithText (g.wire); fileTime = ownedFile().getLastModificationTime(); }
        update();
        return true;
    }
    juce::int64 grantIssued() const { const juce::ScopedLock sl (lock); return grant.valid ? grant.issued : 0; }

private:
    juce::int64 now() const { return cfg.clock ? cfg.clock() : juce::Time::currentTimeMillis(); }
    juce::File ownedFile() const { return cfg.folder.getChildFile ("owned.json"); }
    void update() { open.store (state() != State::closed, std::memory_order_relaxed); }
    void set (Progress p) { const juce::ScopedLock sl (lock); prog = std::move (p); if (prog.phase != Phase::waiting) urlToOpen = {}; }

    void readFile()   // also sees a sign-in made in another program on this computer
    {
        const auto t = ownedFile().getLastModificationTime();
        if (t != fileTime)
        {
            const auto g = readGrant (juce::JSON::parse (ownedFile().loadFileAsString()), cfg.publicKey, cfg.product, cfg.machine);
            const juce::ScopedLock sl (lock);
            fileTime = t; grant = g;
        }
        update();
    }

    void run() override
    {
        while (! threadShouldExit())
        {
            if (wanted.exchange (false)) { signIn(); continue; }
            readFile();
            refresh();
            if (! wanted && ! threadShouldExit()) wait (60000);
        }
    }

    // An owned grant older than 3 days is renewed, an expired one too. No answer: asked again in an hour, the grant stays as it is.
    void refresh()
    {
        juce::String wire;
        { const juce::ScopedLock sl (lock); if (grant.valid && now() - grant.issued > 3 * kDay) wire = grant.wire; }
        if (wire.isEmpty() || ! cfg.network || (lastTry != 0 && now() - lastTry < kDay / 24)) return;
        lastTry = now();
        auto* o = new juce::DynamicObject(); o->setProperty ("grant", juce::JSON::parse (wire));
        int status = 0;
        const auto r = post ("grant/refresh", juce::var (o), status);
        if (status != 200 || ! r.isObject()) return;
        if ((bool) r.getProperty ("ok", false)) adopt (r.getProperty ("grant", {}));
        else if (r.getProperty ("error", {}).toString() == "not owned")   // refunded
        {
            { const juce::ScopedLock sl (lock); grant = {}; ownedFile().deleteFile(); fileTime = ownedFile().getLastModificationTime(); }
            update();
        }
    }

    bool stopped() const { return threadShouldExit() || cancelled || wanted; }
    void finish (Progress p) { const juce::ScopedLock sl (lock); if (! stopped()) set (std::move (p)); }

    void signIn()
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("product", cfg.product); o->setProperty ("machine", cfg.machine); o->setProperty ("name", juce::SystemStats::getComputerName().substring (0, 64));
        int status = 0;
        const auto s = post ("device/start", juce::var (o), status);
        if (stopped()) return;
        const auto device = s.getProperty ("device_code", {}).toString(), url = s.getProperty ("verify_url", {}).toString();
        if (status != 200 || ! (bool) s.getProperty ("ok", false) || device.isEmpty()) { finish ({ Phase::failed, {}, {}, "No connection to subverselab.com. Try again later." }); return; }
        if (! url.startsWith ("https://subverselab.com/")) { finish ({ Phase::failed, {}, {}, "The answer did not come from subverselab.com." }); return; }
        finish ({ Phase::waiting, s.getProperty ("user_code", {}).toString(), url, {} });
        { const juce::ScopedLock sl (lock); if (! stopped()) urlToOpen = url; }
        const int interval = juce::jlimit (1, 30, (int) s.getProperty ("interval", 3));
        const auto until = juce::Time::getMillisecondCounterHiRes() + 1000.0 * juce::jlimit (60, 3600, (int) s.getProperty ("expires_in", 600));
        while (juce::Time::getMillisecondCounterHiRes() < until)
        {
            for (int i = 0; i < interval * 10; ++i) { if (stopped()) return; sleep (100); }
            auto* q = new juce::DynamicObject(); q->setProperty ("device_code", device);
            const auto a = post ("device/poll", juce::var (q), status);
            if (stopped()) return;
            const auto now_ = a.getProperty ("status", {}).toString();
            if (status != 200 || now_.isEmpty() || now_ == "pending") continue;   // a network hiccup: asked again
            if (now_ == "approved")
            {
                if (adopt (a.getProperty ("grant", {}))) finish ({ Phase::done, {}, {}, {} });
                else finish ({ Phase::failed, {}, {}, "The answer from the server did not check out. Try again." });
                return;
            }
            break;
        }
        finish ({ Phase::failed, {}, {}, "The code has expired. Try again." });
    }

    juce::var post (const juce::String& route, const juce::var& body, int& status)
    {
        status = 0;
        juce::WebInputStream s (juce::URL (cfg.apiBase + route).withPOSTData (juce::JSON::toString (body, true)), true);
        s.withConnectionTimeout (6000).withExtraHeaders ("Content-Type: application/json");
        { const juce::ScopedLock sl (streamLock); if (threadShouldExit()) return {}; stream = &s; }
        juce::String text;
        if (s.connect (nullptr)) { status = s.getStatusCode(); text = s.readString().substring (0, 20000); }
        { const juce::ScopedLock sl (streamLock); stream = nullptr; }
        return juce::JSON::parse (text);   // a service failure is plain text: nothing
    }
    void cancelRequest() { const juce::ScopedLock sl (streamLock); if (stream != nullptr) stream->cancel(); }

    const Config cfg;
    juce::int64 firstRun = 0, lastTry = 0;
    juce::CriticalSection lock, streamLock;
    Grant grant; Progress prog; juce::String urlToOpen;
    juce::Time fileTime { 1 };                 // no file has this time: the first read is never skipped
    juce::WebInputStream* stream = nullptr;
    std::atomic<bool> open { false }, wanted { false }, cancelled { false };
    JUCE_DECLARE_NON_COPYABLE (SignIn)
};
} // namespace svl::signin
