#pragma once
// SvlConnect: what a SubverseLab plug-in says to subverselab.com besides its licence (owner 16 Dec 2026, "başla, TUTKAL ile dene").
// Contract: subverselab-plugin-common/docs/CONNECT.md. Two jobs, both written so they never get in the owner's way:
//
//   1. Crash reports. Nothing runs inside a crash (no handler is installed in the host's process). The plug-in leaves a session
//      marker while it is loaded and removes it when it unloads. A marker left by a process that is gone means that process
//      ended without unloading us; the system's own crash report for it (macOS ~/Library/Logs/DiagnosticReports/*.ips, Windows
//      WER ReportArchive) is read, and only if OUR binary is in the crashing thread does a report wait for the user. The panel
//      shows one line at the bottom centre; the report is sent only after the user presses SEND. No user name, no file names.
//   2. Update notice. Once a day the public manifest (/api/download/manifest, versions only) is read; when it lists a newer
//      version for this platform, the same bottom-centre line says so. A click opens the product's page (where the owner's
//      download is). No download, no install, nothing modal. Off in store builds (SVL_CONNECT_UPDATES=0: MuseHub / App Store).
//
// Rules: every network call is on this module's own thread with a short timeout; nothing blocks the audio or message thread;
// no network failure is ever shown. SVL_CONNECT_OFFLINE=1 (tests, snapshot tools) or env SVL_CONNECT_OFF=1: no network at all.
//
// The plug-in defines ONE function, svl::connect::product(), and holds a juce::SharedResourcePointer<svl::connect::Connect>
// in its processor. The editor adds an svl::connect::NoticeLine at the bottom centre. See CONNECT.md "Integration".
#include <JuceHeader.h>

#include <atomic>
#include <deque>
#include <functional>
#include <mutex>

#if JUCE_MAC || JUCE_LINUX || JUCE_IOS
 #include <signal.h>
 #include <errno.h>
 #include <unistd.h>
#elif JUCE_WINDOWS
 // The four Win32 calls this module needs, declared exactly as <windows.h> declares them, so <windows.h> itself (and its
 // min/max/Rectangle/DrawText macros) never reaches the plug-in's own code through this header.
 extern "C" __declspec(dllimport) void* __stdcall OpenProcess (unsigned long, int, unsigned long);
 extern "C" __declspec(dllimport) int __stdcall GetExitCodeProcess (void*, unsigned long*);
 extern "C" __declspec(dllimport) int __stdcall CloseHandle (void*);
 extern "C" __declspec(dllimport) unsigned long __stdcall GetCurrentProcessId (void);
#endif

#ifndef SVL_CONNECT_OFFLINE
 #define SVL_CONNECT_OFFLINE 0
#endif
#ifndef SVL_CONNECT_UPDATES
 #if JUCE_IOS
  #define SVL_CONNECT_UPDATES 0    // Apple forbids self-update; the App Store updates the app
 #else
  #define SVL_CONNECT_UPDATES 1
 #endif
#endif

namespace svl::connect
{
struct Product
{
    juce::String slug;          // site slug: "tutkal"
    juce::String name;          // shown on the panel: "TUTKAL"
    juce::String version;       // JucePlugin_VersionString
    juce::String binaryName;    // the binary's file name without extension, as crash reports list it: "TUTKAL"
};
/** Defined once by the plug-in (e.g. in PluginProcessor.cpp). */
Product product();

inline juce::String apiBase()
{
    const auto env = juce::SystemStats::getEnvironmentVariable ("SVL_CONNECT_API", {});
    if (env.startsWith ("http")) return env.endsWith ("/") ? env : env + "/";
    return "https://subverselab.com/api/";
}

inline bool networkAllowed()
{
   #if SVL_CONNECT_OFFLINE
    return false;
   #else
    return juce::SystemStats::getEnvironmentVariable ("SVL_CONNECT_OFF", {}) != "1";
   #endif
}

inline juce::String platformKey()
{
   #if JUCE_MAC
    return "mac";
   #elif JUCE_WINDOWS
    return "win";
   #else
    return "other";
   #endif
}

/** -1 a < b, 0 equal, 1 a > b. Numeric parts, "1.10.0" > "1.9.3"; anything after a '-' is ignored. */
inline int compareVersions (const juce::String& a, const juce::String& b)
{
    auto parts = [] (const juce::String& v)
    {
        juce::StringArray p;
        p.addTokens (v.upToFirstOccurrenceOf ("-", false, false).trim(), ".", {});
        return p;
    };
    const auto pa = parts (a), pb = parts (b);
    for (int i = 0; i < juce::jmax (pa.size(), pb.size()); ++i)
    {
        const int x = i < pa.size() ? pa[i].getIntValue() : 0;
        const int y = i < pb.size() ? pb[i].getIntValue() : 0;
        if (x != y) return x < y ? -1 : 1;
    }
    return 0;
}

inline juce::File dataFolder (const juce::String& name)
{
   #if SVL_CONNECT_OFFLINE   // tests and snapshot tools never read or write the real folder (a real waiting report stays out of their pictures)
    return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("svl-connect-offline").getChildFile (name);
   #endif
    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    base = base.getChildFile ("Application Support");
   #endif
    return base.getChildFile ("SubverseLab").getChildFile (name).getChildFile ("Connect");
}

inline bool processAlive (int pid)
{
    if (pid <= 0) return false;
   #if JUCE_MAC || JUCE_LINUX || JUCE_IOS
    return ::kill ((pid_t) pid, 0) == 0 || errno == EPERM;
   #elif JUCE_WINDOWS
    void* h = ::OpenProcess (0x1000 /* PROCESS_QUERY_LIMITED_INFORMATION */, 0, (unsigned long) pid);
    if (h == nullptr) return false;
    unsigned long code = 0;
    const bool alive = ::GetExitCodeProcess (h, &code) != 0 && code == 259 /* STILL_ACTIVE */;
    ::CloseHandle (h);
    return alive;
   #else
    return true;
   #endif
}

inline int currentPid()
{
   #if JUCE_WINDOWS
    return (int) ::GetCurrentProcessId();
   #else
    return (int) ::getpid();
   #endif
}

inline juce::String hostName()
{
    juce::String h = juce::PluginHostType().getHostDescription();
    if (h.isEmpty() || h == "Unknown")
        h = juce::File::getSpecialLocation (juce::File::hostApplicationPath).getFileNameWithoutExtension();
    return h.substring (0, 40);
}

/** Only the last path element: a crash report's paths carry the user's account name. */
inline juce::String baseName (const juce::String& p)
{
    return p.fromLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("\\", false, false);
}

//==============================================================================
/** A crash that happened while our binary was in the crashing thread, as it waits for the user's answer. */
struct CrashReport
{
    juce::String id;                 // file name in pending/
    juce::int64 when = 0;            // ms
    juce::String version, host, code, message, stack;
};

namespace parse
{
// macOS .ips (bug_type 309): line 1 is a JSON header, the rest one JSON body with pid, procName, exception, faultingThread,
// threads[].frames[] {imageIndex, imageOffset, symbol}, usedImages[] {name, uuid}. Returns true when ours is in the crashing thread.
inline bool readIps (const juce::String& text, int pid, const juce::String& binaryName, CrashReport& out)
{
    const auto body = juce::JSON::parse (text.fromFirstOccurrenceOf ("\n", false, false));
    if (! body.isObject() || (int) body.getProperty ("pid", -1) != pid) return false;
    const auto* images = body.getProperty ("usedImages", {}).getArray();
    const auto* threads = body.getProperty ("threads", {}).getArray();
    const int ft = (int) body.getProperty ("faultingThread", 0);
    if (images == nullptr || threads == nullptr || ! juce::isPositiveAndBelow (ft, threads->size())) return false;
    const auto* frames = (*threads)[ft].getProperty ("frames", {}).getArray();
    if (frames == nullptr) return false;

    bool ours = false;
    juce::StringArray lines;
    juce::String ourUuid;
    for (int i = 0; i < juce::jmin (frames->size(), 40); ++i)
    {
        const auto& f = (*frames)[i];
        const int ix = (int) f.getProperty ("imageIndex", -1);
        juce::String image = "?";
        if (juce::isPositiveAndBelow (ix, images->size()))
        {
            const auto& im = (*images)[ix];
            image = im.getProperty ("name", "?").toString();
            if (image.isEmpty()) image = baseName (im.getProperty ("path", "?").toString());
            if (image == binaryName) { ours = true; ourUuid = im.getProperty ("uuid", {}).toString(); }
        }
        const auto off = (juce::int64) f.getProperty ("imageOffset", 0);
        auto line = juce::String (i) + " " + image + " +0x" + juce::String::toHexString (off);
        if (const auto sym = f.getProperty ("symbol", {}).toString(); sym.isNotEmpty()) line << " " << sym.substring (0, 80);
        lines.add (line);
    }
    if (! ours) return false;
    const auto ex = body.getProperty ("exception", {});
    out.code = ex.getProperty ("type", {}).toString() + " " + ex.getProperty ("signal", {}).toString();
    out.message = "faulting thread " + juce::String (ft) + " in " + body.getProperty ("procName", {}).toString()
                + (ourUuid.isNotEmpty() ? " | image uuid " + ourUuid : juce::String());
    out.stack = lines.joinIntoString ("\n");
    return true;
}

// Windows WER Report.wer (UTF-16 text, key=value): Sig[3].Value is the fault module. Ours only when it names our binary.
inline bool readWer (const juce::File& wer, const juce::String& binaryName, CrashReport& out)
{
    juce::MemoryBlock mb;
    if (! wer.loadFileAsData (mb)) return false;
    const auto text = juce::String::createStringFromData (mb.getData(), (int) mb.getSize());
    juce::StringPairArray kv;
    for (auto& l : juce::StringArray::fromLines (text))
        if (l.containsChar ('=')) kv.set (l.upToFirstOccurrenceOf ("=", false, false).trim(), l.fromFirstOccurrenceOf ("=", false, false).trim());
    juce::String module, offset, code;
    for (int i = 0; i < 12; ++i)
    {
        const auto n = kv["Sig[" + juce::String (i) + "].Name"];
        const auto v = kv["Sig[" + juce::String (i) + "].Value"];
        if (n.containsIgnoreCase ("Fault Module Name")) module = v;
        else if (n.containsIgnoreCase ("Fault Offset")) offset = v;
        else if (n.containsIgnoreCase ("Exception Code")) code = v;
    }
    if (! module.startsWithIgnoreCase (binaryName)) return false;
    out.code = "0x" + code;
    out.message = "fault module " + baseName (module);
    out.stack = "0 " + baseName (module) + " +0x" + offset;
    return true;
}
} // namespace parse

//==============================================================================
class Connect
{
public:
    enum class Line { none, crash, update };

    Connect() : prod (product()), folder (dataFolder (prod.name.isNotEmpty() ? prod.name : prod.slug)), alive (std::make_shared<std::atomic<bool>> (true))
    {
        if (! folder.getChildFile ("pending").createDirectory() || ! folder.getChildFile ("sessions").createDirectory()) return;
        session = folder.getChildFile ("sessions").getChildFile (juce::String (currentPid()) + ".json");
        auto* o = new juce::DynamicObject();
        o->setProperty ("pid", currentPid());
        o->setProperty ("started", juce::Time::currentTimeMillis());
        o->setProperty ("version", prod.version);
        o->setProperty ("host", hostName());
        session.replaceWithText (juce::JSON::toString (juce::var (o), true));
        if (! networkAllowed()) { scanSessions(); loadPending(); return; }   // offline (the check tools): a few small files, no thread
        worker = std::make_unique<Worker>();
        worker->add ([this] { scanSessions(); loadPending(); });
       #if SVL_CONNECT_UPDATES
        worker->add ([this] { checkUpdate (false); });
       #endif
        worker->startThread (juce::Thread::Priority::low);
    }

    ~Connect()
    {
        *alive = false;
        if (worker != nullptr && ! worker->finish()) (void) worker.release();   // never began: it ends by itself when it does (no job runs)
        session.deleteFile();                    // a clean unload: no crash for this process
    }

    const Product& info() const { return prod; }

    /** What the bottom-centre line shows now. A waiting crash report comes first. */
    Line line() const
    {
        const std::lock_guard<std::mutex> l (m);
        if (! pending.empty()) return Line::crash;
        if (latest.isNotEmpty() && ! updateHidden && compareVersions (latest, prod.version) > 0) return Line::update;
        return Line::none;
    }
    juce::String latestVersion() const { const std::lock_guard<std::mutex> l (m); return latest; }
    CrashReport firstPending() const { const std::lock_guard<std::mutex> l (m); return pending.empty() ? CrashReport() : pending.front(); }

    /** SEND on the crash line: posts the first waiting report, then forgets it whatever the answer (never asked twice). */
    void sendFirst()
    {
        CrashReport r;
        {
            const std::lock_guard<std::mutex> l (m);
            if (pending.empty()) return;
            r = pending.front();
            pending.pop_front();
        }
        folder.getChildFile ("pending").getChildFile (r.id).deleteFile();
        if (worker != nullptr && networkAllowed()) worker->add ([this, r] { post (r); });
    }
    /** NO on the crash line: forgets it. */
    void dropFirst()
    {
        const std::lock_guard<std::mutex> l (m);
        if (pending.empty()) return;
        folder.getChildFile ("pending").getChildFile (pending.front().id).deleteFile();
        pending.pop_front();
    }
    /** The update line was clicked: opens the product page, and the line stays away until a newer version appears. */
    void openUpdate()
    {
        juce::URL ("https://subverselab.com/plugins/" + prod.slug).launchInDefaultBrowser();
        const std::lock_guard<std::mutex> l (m);
        updateHidden = true;
        writeState();
    }

    // For tests: read the session folder again / inject a manifest answer.
    void rescanForTests() { scanSessions(); loadPending(); }
    void setLatestForTests (const juce::String& v) { const std::lock_guard<std::mutex> l (m); latest = v; updateHidden = false; }
    juce::File folderForTests() const { return folder; }

private:
    // One low-priority thread with a job queue. finish() cancels a request in flight (WebInputStream::cancel) so a host that
    // unloads the plug-in never waits on the network.
    class Worker : public juce::Thread
    {
    public:
        Worker() : juce::Thread ("svl-connect") {}
        void add (std::function<void()> f) { { const std::lock_guard<std::mutex> l (qm); q.push_back (std::move (f)); } notify(); }
        // Never kills (stopThread with a timeout ends in TerminateThread; on Windows a thread killed at its start or end leaves
        // the loader lock held and the next thread to end, JUCE's TimerThread, then waits forever). Waits for a job in hand
        // (a request in flight is cancelled here). A thread that has not even begun after 5 s (seen on a busy Windows machine:
        // a low-priority thread still at RtlUserThreadStart) is left behind: false, the caller keeps it alive; when it runs it
        // sees the exit flag and ends without a job.
        bool finish()
        {
            signalThreadShouldExit();
            { const std::lock_guard<std::mutex> l (sm); if (stream != nullptr) stream->cancel(); }
            notify();
            if (waitForThreadToExit (5000)) return true;
            if (! began.load()) return false;
            return waitForThreadToExit (-1);
        }
        juce::String request (const juce::URL& url, const juce::String& postJson, int& status)
        {
            status = 0;
            auto u = postJson.isNotEmpty() ? url.withPOSTData (postJson) : url;
            auto s = std::make_unique<juce::WebInputStream> (u, postJson.isNotEmpty());
            s->withConnectionTimeout (6000);
            s->withExtraHeaders (postJson.isNotEmpty() ? "Content-Type: application/json" : juce::String());
            { const std::lock_guard<std::mutex> l (sm); if (threadShouldExit()) return {}; stream = s.get(); }
            juce::String out;
            if (s->connect (nullptr))
            {
                status = s->getStatusCode();
                out = s->readString().substring (0, 200000);
            }
            { const std::lock_guard<std::mutex> l (sm); stream = nullptr; }
            return out;
        }
        void run() override
        {
            began = true;
            while (! threadShouldExit())
            {
                std::function<void()> job;
                { const std::lock_guard<std::mutex> l (qm); if (! q.empty()) { job = std::move (q.front()); q.pop_front(); } }
                if (job) job(); else wait (-1);
            }
        }
    private:
        std::mutex qm, sm;
        std::atomic<bool> began { false };
        std::deque<std::function<void()>> q;
        juce::WebInputStream* stream = nullptr;
    };

    juce::var readJson (const juce::File& f) const { return juce::JSON::parse (f.loadFileAsString()); }

    void writeState()   // called with m held
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("checked", checkedAt);
        o->setProperty ("latest", latest);
        o->setProperty ("hiddenFor", updateHidden ? latest : juce::String());
        folder.getChildFile ("state.json").replaceWithText (juce::JSON::toString (juce::var (o), true));
    }

    // Leftover markers of processes that are gone: look for the system's crash report of that process.
    void scanSessions()
    {
        const auto now = juce::Time::currentTimeMillis();
        for (auto& f : folder.getChildFile ("sessions").findChildFiles (juce::File::findFiles, false, "*.json"))
        {
            if (f == session) continue;
            const auto s = readJson (f);
            const int pid = (int) s.getProperty ("pid", 0);
            const auto started = (juce::int64) s.getProperty ("started", (juce::int64) 0);
            if (processAlive (pid) && now - started < 30LL * 86400000LL) continue;   // still running (or a recycled pid, then 30 days)
            CrashReport r;
            if (findSystemReport (pid, started, r))
            {
                r.version = s.getProperty ("version", {}).toString();
                r.host = s.getProperty ("host", {}).toString();
                r.id = "crash_" + juce::String (pid) + "_" + juce::String (started) + ".json";
                if (r.when == 0) r.when = started;
                auto* o = new juce::DynamicObject();
                for (auto& [k, v] : std::initializer_list<std::pair<const char*, juce::var>> {
                         { "when", r.when }, { "version", r.version }, { "host", r.host }, { "code", r.code }, { "message", r.message }, { "stack", r.stack } })
                    o->setProperty (k, v);
                folder.getChildFile ("pending").getChildFile (r.id).replaceWithText (juce::JSON::toString (juce::var (o), true));
            }
            f.deleteFile();
        }
    }

    bool findSystemReport (int pid, juce::int64 started, CrashReport& r) const
    {
       #if JUCE_MAC
        const auto dir = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Library/Logs/DiagnosticReports");
        juce::Array<juce::File> files = dir.findChildFiles (juce::File::findFiles, false, "*.ips");
        files.addArray (dir.getChildFile ("Retired").findChildFiles (juce::File::findFiles, false, "*.ips"));
        for (auto& f : files)
        {
            if (f.getLastModificationTime().toMilliseconds() < started - 1000 || f.getSize() > 4 * 1024 * 1024) continue;
            const auto text = f.loadFileAsString();
            if (! text.substring (0, 600).contains ("\"bug_type\":\"309\"")) continue;
            if (parse::readIps (text, pid, prod.binaryName, r)) { r.when = f.getLastModificationTime().toMilliseconds(); return true; }
        }
       #elif JUCE_WINDOWS
        // WER does not name the pid in the folder; take AppCrash folders written after the session started, ours by module name.
        for (auto base : { juce::File::getSpecialLocation (juce::File::windowsLocalAppData), juce::File ("C:\\ProgramData") })
        {
            const auto dir = base.getChildFile ("Microsoft\\Windows\\WER\\ReportArchive");
            for (auto& d : dir.findChildFiles (juce::File::findDirectories, false, "AppCrash_*"))
            {
                const auto t = d.getLastModificationTime().toMilliseconds();
                if (t < started - 1000) continue;
                if (parse::readWer (d.getChildFile ("Report.wer"), prod.binaryName, r)) { r.when = t; r.message << " | pid " << pid; return true; }
            }
        }
       #else
        juce::ignoreUnused (pid, started, r);
       #endif
        return false;
    }

    void loadPending()
    {
        std::deque<CrashReport> list;
        auto files = folder.getChildFile ("pending").findChildFiles (juce::File::findFiles, false, "crash_*.json");
        files.sort();
        for (auto& f : files)
        {
            const auto v = readJson (f);
            if (! v.isObject()) { f.deleteFile(); continue; }
            CrashReport r;
            r.id = f.getFileName();
            r.when = (juce::int64) v.getProperty ("when", (juce::int64) 0);
            if (juce::Time::currentTimeMillis() - r.when > 30LL * 86400000LL) { f.deleteFile(); continue; }   // a month old: never asked
            r.version = v.getProperty ("version", {}).toString();
            r.host = v.getProperty ("host", {}).toString();
            r.code = v.getProperty ("code", {}).toString();
            r.message = v.getProperty ("message", {}).toString();
            r.stack = v.getProperty ("stack", {}).toString();
            list.push_back (r);
        }
        const std::lock_guard<std::mutex> l (m);
        pending = std::move (list);
    }

    void checkUpdate (bool force)
    {
        const auto st = readJson (folder.getChildFile ("state.json"));
        {
            const std::lock_guard<std::mutex> l (m);
            checkedAt = (juce::int64) st.getProperty ("checked", (juce::int64) 0);
            latest = st.getProperty ("latest", {}).toString();
            updateHidden = latest.isNotEmpty() && st.getProperty ("hiddenFor", {}).toString() == latest;
        }
        if (! networkAllowed() || (! force && juce::Time::currentTimeMillis() - checkedAt < 86400000LL)) return;
        int status = 0;
        const auto text = worker->request (juce::URL (apiBase() + "download/manifest"), {}, status);
        if (status != 200) return;                                             // offline or down: say nothing, try tomorrow
        const auto entry = juce::JSON::parse (text).getProperty (juce::Identifier (prod.slug), {});
        auto v = entry.getProperty ("files", {}).getProperty (juce::Identifier (platformKey()), {}).getProperty ("version", {}).toString();
        if (v.isEmpty()) v = entry.getProperty ("version", {}).toString();
        const std::lock_guard<std::mutex> l (m);
        checkedAt = juce::Time::currentTimeMillis();
        if (v.isNotEmpty() && v != latest) { latest = v; updateHidden = false; }
        writeState();
    }

    // The site's existing intake (api/clientErrors.js, kind 'app'): product slug, version, platform, host, code, message, stack.
    void post (const CrashReport& r)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("kind", "app");
        o->setProperty ("product", prod.slug);
        o->setProperty ("version", r.version);
        o->setProperty ("platform", platformKey() + " " + juce::SystemStats::getOperatingSystemName().substring (0, 20));
        o->setProperty ("host", r.host);
        o->setProperty ("operation", "plugin-crash");
        o->setProperty ("code", r.code);
        o->setProperty ("message", r.message);
        o->setProperty ("stack", r.stack.substring (0, 1200));
        int status = 0;
        worker->request (juce::URL (apiBase() + "client-error"), juce::JSON::toString (juce::var (o), true), status);
    }

    Product prod;
    juce::File folder, session;
    std::shared_ptr<std::atomic<bool>> alive;
    mutable std::mutex m;
    std::deque<CrashReport> pending;
    juce::String latest;
    juce::int64 checkedAt = 0;
    bool updateHidden = false;
    std::unique_ptr<Worker> worker;
};

//==============================================================================
/** The bottom-centre line. Invisible when there is nothing to say; never changes the window size; one line, drawn in the
    plug-in's own embedded font and colours. Crash:  "TUTKAL STOPPED UNEXPECTEDLY ON 14 DEC.  SEND REPORT  ·  NO"
    Update: "TUTKAL 1.0.4 IS AVAILABLE  ·  GET IT". */
class NoticeLine : public juce::Component, private juce::Timer
{
public:
    struct Style
    {
        juce::Font font { juce::FontOptions (11.0f) };   // the plug-in passes its embedded face
        juce::Colour text { 0xffF2EFE7 }, action { 0xffC5A059 }, back { 0xe6020f0e }, edge { 0x66C5A059 };
        float tracking = 1.2f;
        float minWidth = 0.0f;       // e.g. the width of a printed plate the line covers
        float padding = 18.0f;
    };
    NoticeLine() { setInterceptsMouseClicks (true, false); startTimerHz (2); timerCallback(); }
    void setStyle (Style s) { style = std::move (s); repaint(); }
    /** For the snapshot tool: draw this line whatever the state is. */
    void forceForSnapshot (Connect::Line l, juce::String v = {}) { forced = l; forcedVersion = std::move (v); timerCallback(); }

    void paint (juce::Graphics& g) override
    {
        if (shown == Connect::Line::none) return;
        const auto parts = segments();
        float total = 0.0f;
        for (auto& p : parts) total += width (p.first);
        // The box fits the text (never narrower than minWidth, never wider than the component), opaque, centred.
        auto r = getLocalBounds().toFloat();
        r = r.withSizeKeepingCentre (juce::jlimit (juce::jmin (style.minWidth, r.getWidth()), r.getWidth(), total + 2.0f * style.padding), r.getHeight());
        g.setColour (style.back.withAlpha (1.0f));
        g.fillRoundedRectangle (r.reduced (0.5f), 3.0f);
        g.setColour (style.edge);
        g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
        float x = r.getCentreX() - total * 0.5f;
        hit.clear();
        for (auto& p : parts)
        {
            const float w = width (p.first);
            g.setColour (p.second.isEmpty() ? style.text : style.action);
            g.setFont (style.font.withExtraKerningFactor (style.tracking / juce::jmax (1.0f, style.font.getHeight())));
            g.drawText (p.first, juce::Rectangle<float> (x, r.getY(), w + 2.0f, r.getHeight()), juce::Justification::centredLeft, false);
            if (p.second.isNotEmpty()) hit.push_back ({ juce::Rectangle<float> (x - 4.0f, r.getY(), w + 8.0f, r.getHeight()), p.second });
            x += w;
        }
    }
    void mouseMove (const juce::MouseEvent& e) override { setMouseCursor (actionAt (e.position).isNotEmpty() ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        const auto a = actionAt (e.position);
        if (a == "send") connect->sendFirst();
        else if (a == "no") connect->dropFirst();
        else if (a == "update") connect->openUpdate();
        timerCallback();
    }

private:
    std::vector<std::pair<juce::String, juce::String>> segments() const   // text, action ("" = plain text)
    {
        const auto name = connect->info().name;
        if (shown == Connect::Line::crash)
        {
            const auto when = juce::Time (crashWhen).formatted ("%d %b").toUpperCase();
            return { { name + " STOPPED UNEXPECTEDLY" + (crashWhen > 0 ? " ON " + when : juce::String()) + ".   ", {} },
                     { "SEND REPORT", "send" }, { dot(), {} }, { "NO", "no" } };
        }
        return { { name + " " + version + " IS AVAILABLE" + dot(), {} }, { "GET IT", "update" } };
    }
    static juce::String dot() { return juce::String::fromUTF8 ("   \xc2\xb7   "); }   // a middle dot, as UTF-8
    float width (const juce::String& t) const
    {
        const auto f = style.font.withExtraKerningFactor (style.tracking / juce::jmax (1.0f, style.font.getHeight()));
        return juce::GlyphArrangement::getStringWidth (f, t);
    }
    juce::String actionAt (juce::Point<float> p) const
    {
        for (auto& h : hit) if (h.first.contains (p)) return h.second;
        return {};
    }
    void timerCallback() override
    {
        const auto l = forced != Connect::Line::none ? forced : connect->line();
        const auto v = forced != Connect::Line::none ? (forcedVersion.isNotEmpty() ? forcedVersion : connect->latestVersion()) : connect->latestVersion();
        const auto w = forced == Connect::Line::crash ? juce::Time::currentTimeMillis() : connect->firstPending().when;
        if (l != shown || v != version || w != crashWhen)
        {
            shown = l; version = v; crashWhen = w;
            setVisible (shown != Connect::Line::none);
            repaint();
        }
    }

    juce::SharedResourcePointer<Connect> connect;
    Style style;
    Connect::Line shown = Connect::Line::none, forced = Connect::Line::none;
    juce::String version, forcedVersion;
    juce::int64 crashWhen = 0;
    std::vector<std::pair<juce::Rectangle<float>, juce::String>> hit;
};
} // namespace svl::connect
