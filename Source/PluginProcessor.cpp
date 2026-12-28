#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    constexpr int kMidiOutChannel = 10;

    // Finds a data folder ("soundfonts", "Drummers") that holds files
    // matching `pattern`: user data dir, system dir, inside the VST3 bundle,
    // next to the executable, the working dir, then up to 5 parent folders.
    juce::File findDataDir (const juce::String& name, const juce::String& pattern)
    {
        std::vector<juce::File> candidates;
#if JUCE_LINUX
        candidates.push_back (juce::File::getSpecialLocation (juce::File::userHomeDirectory)
                                  .getChildFile (".local/share/the-drummer/" + name));
        candidates.push_back (juce::File ("/usr/share/the-drummer/" + name));
#else
        candidates.push_back (juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                                  .getChildFile ("the-drummer/" + name));
#endif
        auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
        candidates.push_back (exe.getParentDirectory().getParentDirectory().getChildFile ("Resources/" + name));
        candidates.push_back (exe.getParentDirectory().getChildFile (name));
        candidates.push_back (juce::File::getCurrentWorkingDirectory().getChildFile (name));
        auto parent = exe.getParentDirectory();
        for (int i = 0; i < 5; ++i, parent = parent.getParentDirectory())
            candidates.push_back (parent.getChildFile (name));

        for (const auto& dir : candidates)
            if (dir.isDirectory() && ! dir.findChildFiles (juce::File::findFiles, false, pattern).isEmpty())
                return dir;
        return {};
    }

    juce::String busName (int g) { return SoundFontManager::groupName (g); }
}

JdrummerAudioProcessor::JdrummerAudioProcessor()
    : AudioProcessor ([]
      {
          // Main stereo out plus one optional stereo bus per kit piece (multi-out).
          // Off by default: the sidechain Follow listens to.
          auto buses = BusesProperties().withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)
                                        .withOutput ("Main", juce::AudioChannelSet::stereo(), true);
          for (int g = 0; g < SoundFontManager::NUM_GROUPS; ++g)
              buses = buses.withOutput (busName (g), juce::AudioChannelSet::stereo(), false);
          return buses;
      }())
{
    soundFontManager.setSoundFontsPath (findDataDir ("soundfonts", "*.sf2"));
    if (library->drummers().empty())
        library->load (findDataDir ("Drummers", "*.json"));

    // A new instance starts with a plain rock drummer on its own kit.
    const auto* style = library->find ("rock-wren");
    if (style == nullptr && ! library->drummers().empty())
        style = &library->drummers().front();
    arrangement = Arrangement::makeDefault (style);
    const auto kits = soundFontManager.getAvailableKits();
    if (style != nullptr && kits.contains (style->kit))
        soundFontManager.loadKit (style->kit);
    else if (! kits.isEmpty())
        soundFontManager.loadKit (kits.contains ("Standard") ? juce::String ("Standard") : kits[0]);
    if (style != nullptr)
        setPreviewTempo (style->tempo);
    arrangement.addListener (this);

    // the clip's notes are written, or the clip is gone and the section plays here again
    auto linkedAt = [this] (int bar)
    {
        for (auto s : Arrangement::sections (arrangement))
            if ((int) s[Arrangement::id::start] == bar && s.hasProperty (Arrangement::id::clip))
                return s;
        return juce::ValueTree();
    };
    link.onWritten = [linkedAt] (int bar, const juce::String& written)
    {
        if (auto s = linkedAt (bar); s.isValid())
            s.setProperty (Arrangement::id::clip, written, nullptr);
    };
    link.onGone = [linkedAt] (int bar)
    {
        if (auto s = linkedAt (bar); s.isValid())
            s.removeProperty (Arrangement::id::clip, nullptr);
    };

    rebuildPerformance();
    setPreviewLoop (0.0, performance->lengthPpq);   // the editor narrows it to the selected sections
    startTimerHz (5);
}

JdrummerAudioProcessor::~JdrummerAudioProcessor()
{
    stopTimer();
    arrangement.removeListener (this);
    cancelPendingUpdate();
}

void JdrummerAudioProcessor::rebuildPerformance()
{
    auto p = Arrangement::render (arrangement, *library);
    setPerformance (std::move (p));
    if (link.isEnabled())
        link.setClips (arrangement[Arrangement::id::clipTrack], SoundCraftLink::clipsOf (arrangement, *performance));
}

void JdrummerAudioProcessor::setDrummer (const juce::String& id)
{
    const auto* style = library->find (id);
    if (style == nullptr)
        return;
    arrangement.setProperty (Arrangement::id::drummer, id, &undoManager);
    if (soundFontManager.getAvailableKits().contains (style->kit))
        soundFontManager.loadKit (style->kit);
    setPreviewTempo (style->tempo);
}

void JdrummerAudioProcessor::prepareToPlay (double newSampleRate, int samplesPerBlock)
{
    sampleRate = newSampleRate;
    soundFontManager.prepare (newSampleRate, samplesPerBlock);
    follow.prepare (newSampleRate);
    midiOut.ensureSize (4096);
    expectedPpq = -1.0;
}

bool JdrummerAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;
    for (const auto& in : layouts.inputBuses)
        if (in.size() > 2)
            return false;
    for (int i = 1; i < layouts.outputBuses.size(); ++i)
        if (! layouts.outputBuses[i].isDisabled() && layouts.outputBuses[i] != juce::AudioChannelSet::stereo())
            return false;
    return true;
}

void JdrummerAudioProcessor::triggerNote (int note, float velocity)
{
    padFifo.write (1).forEach ([&] (int i)
    {
        padEvents[(size_t) i] = { (juce::uint8) note, (juce::uint8) juce::jlimit (0, 127, juce::roundToInt (velocity * 127.0f)) };
    });
}

void JdrummerAudioProcessor::addBlockEvent (BlockEvent e)
{
    if (numBlockEvents < (int) blockEvents.size())
        blockEvents[(size_t) numBlockEvents++] = e;
}

// Adds the performance events of [fromPpq, toPpq) at their sample offsets. The
// window is shifted by half a sample so an event belongs to the block its
// rounded sample falls in: none is lost or doubled at block boundaries.
void JdrummerAudioProcessor::collectGenerated (double fromPpq, double toPpq, double samplesPerPpq, int sampleBase, bool skipLinked)
{
    if (audioPerformance == nullptr || toPpq <= fromPpq)
        return;
    const double half = 0.5 / samplesPerPpq;
    const auto& ev = audioPerformance->events;
    auto it = std::lower_bound (ev.begin(), ev.end(), fromPpq - half,
                                [] (const DrumEvent& e, double p) { return e.ppq < p; });
    for (; it != ev.end() && it->ppq < toPpq - half; ++it)
        if (! (skipLinked && audioPerformance->isLinked (it->ppq)))   // a linked clip plays those
            addBlockEvent ({ sampleBase + std::max (0, (int) std::lround ((it->ppq - fromPpq) * samplesPerPpq)),
                           it->note, it->velocity, true });
}

void JdrummerAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    numBlockEvents = 0;
    midiOut.clear();
    exchange.update (audioPerformance);

    // Transport: the host's when it plays, otherwise the preview clock.
    double tempo = previewTempo, hostPpq = 0.0;
    bool hostPlaying = false;
    if (auto* head = getPlayHead())
        if (auto pos = head->getPosition())
        {
            if (auto bpm = pos->getBpm()) tempo = *bpm;
            if (auto ppq = pos->getPpqPosition()) hostPpq = *ppq;
            hostPlaying = pos->getIsPlaying();
        }
    currentTempo = tempo;
    const double samplesPerPpq = sampleRate * 60.0 / tempo;
    const double blockPpq = numSamples / samplesPerPpq;
    const bool running = hostPlaying || previewPlaying;

    if (! hostPlaying)
        follow.stop (expectedPpq);
    if (wasRunning && ! running)
    {
        soundFontManager.allNotesOff();
        midiOut.addEvent (juce::MidiMessage::allNotesOff (kMidiOutChannel), 0);
        expectedPpq = -1.0;
    }

    if (hostPlaying)
    {
        // Small rounding differences continue the previous block; anything
        // else is a seek or a loop jump: release what rings and start there.
        double from = hostPpq;
        if (expectedPpq >= 0.0 && std::abs (hostPpq - expectedPpq) < 1.0e-3)
            from = expectedPpq;
        else if (expectedPpq >= 0.0)
        {
            follow.stop (expectedPpq);
            soundFontManager.allNotesOff();
            midiOut.addEvent (juce::MidiMessage::allNotesOff (kMidiOutChannel), 0);
        }
        if (isSidechainOn())
            follow.process (getBusBuffer (buffer, true, 0), from, samplesPerPpq);
        collectGenerated (from, from + blockPpq, samplesPerPpq, 0, link.isEnabled());   // elsewhere no clip plays them
        expectedPpq = from + blockPpq;
        playPositionPpq = from;
        previewPpq = 0.0;
    }
    else if (previewPlaying)
    {
        const double start = loopStart, end = loopEnd;
        if (previewPpq < start || previewPpq >= end)
            previewPpq = start;
        const double to = previewPpq + blockPpq;
        if (to <= end || end <= start)
            collectGenerated (previewPpq, to, samplesPerPpq, 0);
        else
        {
            collectGenerated (previewPpq, end, samplesPerPpq, 0);
            collectGenerated (start, start + (to - end), samplesPerPpq, (int) ((end - previewPpq) * samplesPerPpq));
        }
        playPositionPpq = previewPpq;
        previewPpq = to <= end || end <= start ? to : start + (to - end);
    }
    wasRunning = running;
    playing = running;
    buffer.clear();   // the sidechain shares channels with the outputs: heard above, now silence

    // Pads and incoming MIDI play the kit too (not echoed to MIDI out).
    padFifo.read (padFifo.getNumReady()).forEach ([&] (int i)
    {
        addBlockEvent ({ 0, padEvents[(size_t) i].note, padEvents[(size_t) i].velocity, false });
    });
    for (const auto m : midiMessages)
    {
        const auto msg = m.getMessage();
        if (msg.isNoteOnOrOff())
            addBlockEvent ({ m.samplePosition, (juce::uint8) msg.getNoteNumber(),
                             (juce::uint8) (msg.isNoteOn() ? msg.getVelocity() : 0), false });
    }

    std::stable_sort (blockEvents.begin(), blockEvents.begin() + numBlockEvents,
                      [] (const BlockEvent& a, const BlockEvent& b) { return a.offset < b.offset; });

    std::array<int, SoundFontManager::NUM_GROUPS> busChannels;
    for (int g = 0; g < SoundFontManager::NUM_GROUPS; ++g)
    {
        auto* bus = getBus (false, g + 1);
        busChannels[(size_t) g] = bus != nullptr && bus->isEnabled()
                                      ? getChannelIndexInProcessBlockBuffer (false, g + 1, 0) : -1;
    }

    // Render up to each event, apply it, continue: sample-accurate timing.
    int rendered = 0;
    for (int i = 0; i < numBlockEvents; ++i)
    {
        const auto& e = blockEvents[(size_t) i];
        const int at = juce::jlimit (0, numSamples - 1, e.offset);
        soundFontManager.render (buffer, rendered, at - rendered, busChannels);
        rendered = std::max (rendered, at);

        if (e.velocity > 0)   // drums are one-shots: the kit ignores note-offs
        {
            soundFontManager.noteOn (e.note, e.velocity / 127.0f);
            triggered[(size_t) (e.note >> 6)].fetch_or (juce::uint64 (1) << (e.note & 63));
        }

        if (e.toMidiOut)
            midiOut.addEvent (e.velocity > 0 ? juce::MidiMessage::noteOn (kMidiOutChannel, e.note, e.velocity)
                                             : juce::MidiMessage::noteOff (kMidiOutChannel, e.note), at);
    }
    soundFontManager.render (buffer, rendered, numSamples - rendered, busChannels);

    midiMessages.swapWith (midiOut);
}

void JdrummerAudioProcessor::pollFollow()
{
    follow.forEachHeardBar ([this] (const FollowListener::HeardBar& b) { Arrangement::setFollowBar (arrangement, b.bar, b.steps); });
}

juce::VST3ClientExtensions* JdrummerAudioProcessor::getVST3ClientExtensions()
{
    // The only audio input is a sidechain (an aux bus), not a main input.
    struct SidechainOnly : juce::VST3ClientExtensions
    {
        bool getPluginHasMainInput() const override { return false; }
    };
    static SidechainOnly extensions;
    return &extensions;
}

juce::AudioProcessorEditor* JdrummerAudioProcessor::createEditor()
{
    return new JdrummerAudioProcessorEditor (*this);
}

void JdrummerAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::ValueTree state ("JdrummerState");
    state.setProperty ("kit", soundFontManager.getCurrentKitName(), nullptr);
    state.setProperty ("kitPreset", soundFontManager.getCurrentPresetIndex(), nullptr);
    state.setProperty ("master", soundFontManager.getMasterGain(), nullptr);
    state.setProperty ("uiScale", uiScale.load(), nullptr);
    juce::ValueTree mixer ("Mixer");
    for (int g = 0; g < SoundFontManager::NUM_GROUPS; ++g)
    {
        juce::ValueTree strip ("Strip");
        strip.setProperty ("group", g, nullptr);
        strip.setProperty ("gain", soundFontManager.getGroupGain (g), nullptr);
        strip.setProperty ("pan", soundFontManager.getGroupPan (g), nullptr);
        strip.setProperty ("mute", soundFontManager.getGroupMute (g), nullptr);
        strip.setProperty ("solo", soundFontManager.getGroupSolo (g), nullptr);
        mixer.appendChild (strip, nullptr);
    }
    state.appendChild (mixer, nullptr);
    state.appendChild (arrangement.createCopy(), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void JdrummerAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr)
        return;
    const auto state = juce::ValueTree::fromXml (*xml);
    if (! state.hasType ("JdrummerState"))
        return;

    const juce::String kit = state.getProperty ("kit");
    if (kit.isNotEmpty() && kit != soundFontManager.getCurrentKitName())
        soundFontManager.loadKit (kit);
    soundFontManager.setPreset (state.getProperty ("kitPreset", 0));
    soundFontManager.setMasterGain (state.getProperty ("master", 0.4f));
    uiScale = (float) state.getProperty ("uiScale", 1.0f);
    for (const auto strip : state.getChildWithName ("Mixer"))
    {
        const int g = strip.getProperty ("group", -1);
        if (g < 0 || g >= SoundFontManager::NUM_GROUPS)
            continue;
        soundFontManager.setGroupGain (g, strip.getProperty ("gain", 1.0f));
        soundFontManager.setGroupPan (g, strip.getProperty ("pan", 0.0f));
        soundFontManager.setGroupMute (g, strip.getProperty ("mute", false));
        soundFontManager.setGroupSolo (g, strip.getProperty ("solo", false));
    }
    if (const auto saved = state.getChildWithName (Arrangement::id::arrangement); saved.isValid())
    {
        arrangement.copyPropertiesAndChildrenFrom (saved, nullptr);
        undoManager.clearUndoHistory();
        rebuildPerformance();
        setPreviewLoop (0.0, performance->lengthPpq);
    }
    if (onKitLoaded)
        onKitLoaded();
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new JdrummerAudioProcessor();
}
