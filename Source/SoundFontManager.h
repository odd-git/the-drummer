#pragma once

#include "JuceHeader.h"
#include <array>
#include <atomic>
#include <vector>

struct tsf;

struct PresetInfo
{
    int index;
    juce::String name;
};

// Plays an SF2 kit with one TinySoundFont instance per kit piece ("group").
// The file is loaded once; the other instances share its samples (tsf_copy).
// Every note goes only to its piece's instance, so the main output is the sum
// of the pieces and each multi-out bus carries exactly one piece.
//
// Threads: loadKit/setPreset/prepare run on the message thread and hold
// the lock only to swap state. noteOn/noteOff/render run on the audio thread.
// Mixer setters are atomics and can be called from anywhere.
class SoundFontManager
{
public:
    static constexpr int NUM_GROUPS = 16;
    static int groupForNote (int midiNote);
    static const char* groupName (int group);

    SoundFontManager();
    ~SoundFontManager();

    void setSoundFontsPath (const juce::File& path) { soundFontsPath = path; }
    juce::File getSoundFontsPath() const { return soundFontsPath; }
    juce::StringArray getAvailableKits() const;
    bool loadKit (const juce::String& kitName);
    juce::String getCurrentKitName() const;

    std::vector<PresetInfo> getAvailablePresets() const;
    int getCurrentPresetIndex() const { return currentPresetIndex; }
    bool setPreset (int presetIndex);

    void prepare (double sampleRate, int maxBlockSize);

    // Audio thread
    void noteOn (int note, float velocity);
    void noteOff (int note);
    void allNotesOff();
    // Adds [start, start+num) of every piece into the main bus (channels 0/1)
    // and copies each piece into its own bus when busChannels[g] >= 0.
    void render (juce::AudioBuffer<float>& out, int start, int num,
                 const std::array<int, NUM_GROUPS>& busChannels);

    // Mixer, per piece. Gain is linear, pan is -1 (left) .. +1 (right).
    void setGroupGain (int g, float gain)   { mixer[(size_t) g].gain = gain; }
    void setGroupPan (int g, float pan)     { mixer[(size_t) g].pan = juce::jlimit (-1.0f, 1.0f, pan); }
    void setGroupMute (int g, bool muted)   { mixer[(size_t) g].mute = muted; }
    void setGroupSolo (int g, bool soloed)  { mixer[(size_t) g].solo = soloed; }
    float getGroupGain (int g) const        { return mixer[(size_t) g].gain; }
    float getGroupPan (int g) const         { return mixer[(size_t) g].pan; }
    bool getGroupMute (int g) const         { return mixer[(size_t) g].mute; }
    bool getGroupSolo (int g) const         { return mixer[(size_t) g].solo; }
    void setMasterGain (float gain)         { masterGain = gain; }
    float getMasterGain() const             { return masterGain; }

private:
    struct Strip
    {
        std::atomic<float> gain { 1.0f }, pan { 0.0f };
        std::atomic<bool> mute { false }, solo { false };
    };
    std::array<Strip, NUM_GROUPS> mixer;
    std::atomic<float> masterGain { 0.4f };

    // Audio-thread state
    std::array<tsf*, NUM_GROUPS> instances {};
    std::array<float, NUM_GROUPS> appliedPan {}, appliedGain {};
    std::vector<float> scratch;

    juce::File soundFontsPath;
    juce::String currentKitName;
    std::vector<PresetInfo> availablePresets;
    int currentPresetIndex = 0;
    double currentSampleRate = 44100.0;

    mutable juce::CriticalSection lock;

    void configure (tsf* f) const;
    bool audible (int g) const;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SoundFontManager)
};
