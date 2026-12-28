#include "SoundCraftLink.h"
#include <cstring>

namespace
{
    const juce::String instrumentId = "vst3:ABCDEF019182FAEB4F6464475444726D";   // this plugin, as SoundCraft names it

    juce::String position (int bar) { return "bars_beats:" + juce::String (bar + 1) + "|1|000"; }
    juce::var list (juce::var v) { return juce::Array<juce::var> { v }; }
    bool ok (const juce::var& reply) { return (bool) reply["ok"]; }
    juce::var first (const juce::var& array) { return array.size() > 0 ? array[0] : juce::var(); }
}

SoundCraftLink::SoundCraftLink (int controlPort) : juce::Thread ("SoundCraft link"), port (controlPort)
{
    if (port > 0)
        startThread();
}

SoundCraftLink::~SoundCraftLink()
{
    stopThread (3000);
    cancelPendingUpdate();
}

int SoundCraftLink::portOfThisProcess()
{
    // only inside SoundCraft: elsewhere the port would reach another program's session
    if (! juce::File::getSpecialLocation (juce::File::hostApplicationPath).getFileName().containsIgnoreCase ("soundcraft"))
        return 0;
    if (const auto env = juce::SystemStats::getEnvironmentVariable ("SOUNDCRAFT_CONTROL_PORT", {}); env.isNotEmpty())
        return env.getIntValue();
#if JUCE_LINUX
    juce::MemoryBlock cmdline;   // the arguments, each ending in a NUL
    juce::File ("/proc/self/cmdline").loadFileAsData (cmdline);
    cmdline.append ("", 1);
    juce::StringArray args;
    for (auto* p = (const char*) cmdline.getData(), *end = p + cmdline.getSize() - 1; p < end; p += std::strlen (p) + 1)
        args.add (juce::String::fromUTF8 (p));
    for (int i = 0; i < args.size(); ++i)
    {
        if (args[i] == "--control")
            return args[i + 1].getIntValue();
        if (args[i].startsWith ("--control="))
            return args[i].fromFirstOccurrenceOf ("=", false, false).getIntValue();
    }
#endif
    return 0;
}

juce::String SoundCraftLink::hashOf (const juce::MemoryBlock& midi)
{
    return juce::String::toHexString (midi.toBase64Encoding().hashCode64());
}

std::map<int, SoundCraftLink::Clip> SoundCraftLink::clipsOf (const juce::ValueTree& arrangement, const Performance& perf)
{
    namespace id = Arrangement::id;
    std::map<int, Clip> clips;
    for (const auto& s : Arrangement::sections (arrangement))
        if (s.hasProperty (id::clip))
        {
            const int start = s[id::start], bars = s[id::length];
            juce::MemoryOutputStream out;
            Arrangement::toMidi (perf, start * 4.0, (start + bars) * 4.0, 0.0).writeTo (out);
            clips[start] = { bars, out.getMemoryBlock(), s[id::clip].toString() };
        }
    return clips;
}

juce::var SoundCraftLink::object (std::initializer_list<std::pair<const char*, juce::var>> properties)
{
    auto* o = new juce::DynamicObject();
    for (const auto& [name, value] : properties)
        o->setProperty (name, value);
    return juce::var (o);
}

juce::var SoundCraftLink::request (juce::StreamingSocket& s, const juce::String& method, const juce::var& params,
                                   int timeoutMs, const std::function<bool()>& shouldStop)
{
    static std::atomic<int> nextId { 0 };
    const auto line = juce::JSON::toString (object ({ { "id", ++nextId }, { "method", method }, { "params", params } }), true) + "\n";
    if (s.write (line.toRawUTF8(), (int) line.getNumBytesAsUTF8()) < 0)
        return {};

    juce::MemoryOutputStream reply;
    const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    while (juce::Time::getMillisecondCounter() < deadline && ! (shouldStop && shouldStop()))
    {
        const int ready = s.waitUntilReady (true, 100);
        if (ready < 0)
            return {};
        if (ready == 0)
            continue;
        char buffer[8192];
        const int n = s.read (buffer, (int) sizeof buffer, false);
        if (n <= 0)
            return {};
        reply.write (buffer, (size_t) n);
        if (std::memchr (buffer, '\n', (size_t) n) != nullptr)   // one request at a time: one reply line
            return juce::JSON::parse (reply.toUTF8());
    }
    return {};
}

juce::var SoundCraftLink::call (const juce::String& method, const juce::var& params)
{
    if (socket == nullptr)
    {
        socket = std::make_unique<juce::StreamingSocket>();
        if (! socket->connect ("127.0.0.1", port, 1000))
        {
            socket.reset();
            return {};
        }
    }
    auto reply = request (*socket, method, params, 10000, [this] { return threadShouldExit(); });
    if (reply.isVoid())
        socket.reset();   // a late reply would answer the next request
    return reply;
}

juce::var SoundCraftLink::execute (const juce::String& command, const juce::var& params)
{
    return call ("engine.execute", object ({ { "command", command }, { "params", params } }));
}

// The session, and the tracks playing The Drummer from it.
juce::var SoundCraftLink::inspect()
{
    auto reply = call ("session.inspect", {});
    std::vector<Track> found;
    if (auto* tracks = reply["result"]["tracks"].getArray())
        for (const auto& t : *tracks)
            if (t["instrument"].toString() == instrumentId)
                found.push_back ({ (int) t["id"], t["name"].toString() });
    const juce::ScopedLock sl (lock);
    seenTracks = found;
    return reply["result"];
}

std::vector<SoundCraftLink::Track> SoundCraftLink::tracks()
{
    const juce::ScopedLock sl (lock);
    lookAgain = true;
    notify();
    return seenTracks;
}

void SoundCraftLink::setClips (int track, std::map<int, Clip> clips)
{
    {
        const juce::ScopedLock sl (lock);
        for (const auto& w : wanted)
            if (clips.count (w.first) == 0)
                dropped.insert (w.first);
        wantedTrack = track;
        wanted = std::move (clips);
    }
    notify();
}

void SoundCraftLink::post (int bar, const juce::String& written)
{
    {
        const juce::ScopedLock sl (lock);
        results.push_back ({ bar, written });
    }
    triggerAsyncUpdate();
}

void SoundCraftLink::handleAsyncUpdate()
{
    decltype (results) done;
    {
        const juce::ScopedLock sl (lock);
        std::swap (done, results);
    }
    for (const auto& [bar, written] : done)
    {
        if (written.isEmpty() && onGone)
            onGone (bar);
        else if (written.isNotEmpty() && onWritten)
            onWritten (bar, written);
    }
}

// Writes the clip at `bar`. False when SoundCraft does not answer: try later.
bool SoundCraftLink::write (int bar, const Clip& clip)
{
    const auto hash = hashOf (clip.midi);
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("the-drummer").getChildFile ("linked-" + juce::String (bar + 1) + ".mid");
    file.getParentDirectory().createDirectory();
    if (! file.replaceWithData (clip.midi.getData(), clip.midi.getSize()))
        return false;

    const auto imported = execute ("file.import_midi", object ({ { "path", file.getFullPathName() }, { "at", position (bar) } }));
    if (imported.isVoid())
        return false;
    const auto scratch = first (imported["result"]["tracks"]);

    // the imported clip, and whether ours is still where it was
    const auto session = inspect();
    juce::var importedClip;
    bool trackThere = false, clipThere = false;
    if (auto* tracks = session["tracks"].getArray())
        for (const auto& t : *tracks)
        {
            if (t["id"] == scratch)
                importedClip = first (t["clips"]);
            if ((int) t["id"] == liveTrack)
                trackThere = true;
        }
    if (auto* tracks = session["tracks"].getArray())
        for (const auto& t : *tracks)
            if ((int) t["id"] == liveTrack)
                if (auto* clips = t["clips"].getArray())
                    for (const auto& c : *clips)
                        clipThere = clipThere || (! importedClip.isVoid() && c["start"] == importedClip["start"]);

    bool done = ok (imported) && ! importedClip.isVoid() && trackThere && (clipThere || live.count (bar) == 0);
    if (done)
    {
        done = ok (execute ("edit.clear", object ({ { "tracks", list (liveTrack) }, { "start", position (bar) },
                                                    { "end", position (bar + clip.bars) } })))
            && ok (execute ("edit.move_clips", object ({ { "clips", list (importedClip["id"]) }, { "to", importedClip["start"] },
                                                         { "track", liveTrack } })));
    }
    if (! scratch.isVoid())
        execute ("track.delete", object ({ { "tracks", list (scratch) } }));
    file.deleteFile();

    // ponytail: a reply lost halfway leaves a scratch track behind; delete it by hand
    if (done)
    {
        live[bar] = { clip.bars, hash };
        post (bar, hash);
    }
    else
    {
        live.erase (bar);
        gone.insert (bar);
        post (bar, {});
    }
    return true;
}

bool SoundCraftLink::remove (int bar, int bars)
{
    // ponytail: clears the section's bars on the track, whatever sits there now
    if (execute ("edit.clear", object ({ { "tracks", list (liveTrack) }, { "start", position (bar) }, { "end", position (bar + bars) } })).isVoid())
        return false;
    live.erase (bar);
    return true;
}

void SoundCraftLink::run()
{
    juce::uint32 lastLook = 0;
    while (! threadShouldExit())
    {
        int track;
        std::map<int, Clip> want;
        bool look;
        {
            const juce::ScopedLock sl (lock);
            track = wantedTrack;
            want = wanted;
            for (int bar : dropped)   // unlinked and maybe linked again: no longer gone
                gone.erase (bar);
            dropped.clear();
            look = lookAgain || (seenTracks.empty() && juce::Time::getMillisecondCounter() - lastLook > 5000);
            lookAgain = false;
        }
        if (track != liveTrack)   // ponytail: the clips on the old track stay there
        {
            live.clear();
            gone.clear();
            liveTrack = track;
        }
        for (auto it = gone.begin(); it != gone.end();)
            it = want.count (*it) > 0 ? std::next (it) : gone.erase (it);

        // one job, then look at what is wanted again: the latest notes win
        int job = 0;   // 0 none, 1 done, -1 SoundCraft did not answer
        for (const auto& [bar, info] : std::map<int, std::pair<int, juce::String>> (live))
            if (job == 0 && want.count (bar) == 0)
                job = remove (bar, info.first) ? 1 : -1;
        for (const auto& [bar, clip] : want)
        {
            if (job != 0 || gone.count (bar) > 0 || track <= 0)
                continue;
            const auto hash = hashOf (clip.midi);
            const auto it = live.find (bar);
            if (it == live.end() && clip.written == hash)   // written before this run
                live[bar] = { clip.bars, hash };
            else if (it == live.end() || it->second.second != hash)
                job = write (bar, clip) ? 1 : -1;
        }
        if (job == 1)
            continue;
        if (look || job == -1)
        {
            inspect();
            lastLook = juce::Time::getMillisecondCounter();
        }
        wait (job == -1 ? 2000 : 5000);
    }
}
