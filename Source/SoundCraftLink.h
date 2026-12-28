#pragma once

#include "Arrangement.h"
#include <map>
#include <set>

// Keeps MIDI clips in a SoundCraft session in step with the linked sections,
// through SoundCraft's control channel: JSON lines on a TCP port of localhost,
// open when SoundCraft runs with --control PORT or SOUNDCRAFT_CONTROL_PORT.
//
// A clip is rewritten whole: the MIDI is imported on a scratch track, the
// section's bars are cleared on the drummer's track, the imported clip moves
// there and the scratch track goes. That is 4 undo steps in SoundCraft and
// about 0.2 s, however many notes.
//
// SoundCraft serves requests on its UI thread, which is the plugin's message
// thread too, so all of it runs on a worker thread. The worker always writes
// the latest notes (a drag does not queue old ones), and results come back on
// the message thread.
class SoundCraftLink : private juce::Thread, private juce::AsyncUpdater
{
public:
    struct Clip
    {
        int bars = 0;
        juce::MemoryBlock midi;   // a MIDI file without tempo: importing a tempo sets the session's
        juce::String written;     // hashOf the notes last written, as the section keeps it
    };
    struct Track { int id; juce::String name; };

    explicit SoundCraftLink (int port = portOfThisProcess());
    ~SoundCraftLink() override;

    // The control port, when this process is SoundCraft started with one; 0 otherwise.
    static int portOfThisProcess();
    bool isEnabled() const { return port > 0; }

    // The tracks playing The Drummer, as last seen (empty while SoundCraft does
    // not answer); asking also looks again, for the next call.
    std::vector<Track> tracks();

    // Message thread: the clips there should be on `track`, by first bar (0-based).
    void setClips (int track, std::map<int, Clip>);

    std::function<void (int bar, const juce::String& written)> onWritten;   // message thread
    std::function<void (int bar)> onGone;   // the clip was deleted or moved in SoundCraft
    using juce::AsyncUpdater::handleUpdateNowIfNeeded;   // delivers them now (a test without a message loop)

    static juce::String hashOf (const juce::MemoryBlock& midi);
    // The linked sections of `arrangement`, with what they play in `performance`.
    static std::map<int, Clip> clipsOf (const juce::ValueTree& arrangement, const Performance&);

    // One request, blocking until its reply; void if none came within
    // `timeoutMs`. Never call it on SoundCraft's UI thread.
    static juce::var request (juce::StreamingSocket&, const juce::String& method, const juce::var& params,
                              int timeoutMs, const std::function<bool()>& shouldStop = {});
    static juce::var object (std::initializer_list<std::pair<const char*, juce::var>>);

private:
    void run() override;
    void handleAsyncUpdate() override;
    juce::var call (const juce::String& method, const juce::var& params);
    juce::var execute (const juce::String& command, const juce::var& params);
    juce::var inspect();
    bool write (int bar, const Clip&);
    bool remove (int bar, int bars);
    void post (int bar, const juce::String& written);

    const int port;
    std::unique_ptr<juce::StreamingSocket> socket;

    juce::CriticalSection lock;   // guards what follows
    int wantedTrack = 0;
    std::map<int, Clip> wanted;
    std::set<int> dropped;   // bars no longer wanted since the worker last looked
    std::vector<Track> seenTracks;
    bool lookAgain = true;
    std::vector<std::pair<int, juce::String>> results;   // bar, written ("" = gone)

    // worker thread only: what SoundCraft holds, by bar (bars, hash)
    int liveTrack = 0;
    std::map<int, std::pair<int, juce::String>> live;
    std::set<int> gone;   // reported gone, until the section stops asking for it
};
