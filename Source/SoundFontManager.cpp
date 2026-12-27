#define TSF_IMPLEMENTATION
#include "tsf.h"
#include "SoundFontManager.h"

namespace
{
    constexpr int kDrumChannel = 9;
    constexpr int kVoicesPerPiece = 16;

    // tsf pan argument: 0.5 = the kit's own pan, offset ±0.5 = hard left/right.
    float tsfPan (float pan) { return 0.5f + 0.5f * pan; }
}

int SoundFontManager::groupForNote (int note)
{
    switch (note)
    {
        case 35: case 36:                   return 0;   // Kick
        case 38: case 40:                   return 1;   // Snare
        case 37:                            return 2;   // Side stick
        case 42: case 44: case 46:          return 3;   // Hi-hat (one piece: open/pedal choke closed)
        case 48: case 50:                   return 4;   // Tom high
        case 45: case 47:                   return 5;   // Tom mid
        case 41: case 43:                   return 6;   // Tom low
        case 49: case 52: case 55: case 57: return 7;   // Crash / splash / china
        case 51: case 53: case 59:          return 8;   // Ride
        case 39:                            return 9;   // Clap
        case 54:                            return 10;  // Tambourine
        case 69: case 70: case 82:          return 11;  // Shaker / cabasa / maracas
        case 56:                            return 12;  // Cowbell
        default:
            if (note >= 60 && note <= 68)   return 13;  // Bongos, congas, timbales, agogo
            if (note >= 71 && note <= 81)   return 14;  // Whistle, guiro, claves, block, cuica, triangle
            return 15;
    }
}

const char* SoundFontManager::groupName (int g)
{
    static const char* names[NUM_GROUPS] = {
        "Kick", "Snare", "Side Stick", "Hi-Hat", "Tom High", "Tom Mid", "Tom Low", "Crash",
        "Ride", "Clap", "Tambourine", "Shaker", "Cowbell", "Hand Perc", "Perc", "Other"
    };
    return g >= 0 && g < NUM_GROUPS ? names[g] : "";
}

SoundFontManager::SoundFontManager() = default;

SoundFontManager::~SoundFontManager()
{
    for (auto* f : instances)
        tsf_close (f);
}

juce::StringArray SoundFontManager::getAvailableKits() const
{
    juce::StringArray kits;
    if (soundFontsPath.isDirectory())
        for (const auto& file : soundFontsPath.findChildFiles (juce::File::findFiles, false, "*.sf2"))
            kits.add (file.getFileNameWithoutExtension());
    kits.sort (true);
    return kits;
}

juce::String SoundFontManager::getCurrentKitName() const
{
    const juce::ScopedLock sl (lock);
    return currentKitName;
}

std::vector<PresetInfo> SoundFontManager::getAvailablePresets() const
{
    const juce::ScopedLock sl (lock);
    return availablePresets;
}

void SoundFontManager::configure (tsf* f) const
{
    tsf_set_output (f, TSF_STEREO_UNWEAVED, (int) currentSampleRate, 0.0f);
    tsf_set_max_voices (f, kVoicesPerPiece);   // preallocates: no allocation on note-on
    tsf_channel_set_presetnumber (f, kDrumChannel, 0, 1);
}

bool SoundFontManager::loadKit (const juce::String& kitName)
{
    auto file = soundFontsPath.getChildFile (kitName + ".sf2");
    if (! file.existsAsFile())
        return false;

    // Disk I/O and setup happen outside the lock the audio thread uses.
    std::array<tsf*, NUM_GROUPS> fresh {};
    fresh[0] = tsf_load_filename (file.getFullPathName().toRawUTF8());
    if (fresh[0] == nullptr)
        return false;
    for (int g = 1; g < NUM_GROUPS; ++g)
        fresh[(size_t) g] = tsf_copy (fresh[0]);

    std::vector<PresetInfo> presets;
    for (int i = 0; i < tsf_get_presetcount (fresh[0]); ++i)
        presets.push_back ({ i, juce::String (tsf_get_presetname (fresh[0], i)) });

    {
        const juce::ScopedLock sl (lock);
        for (auto* f : fresh)
            configure (f);
        std::swap (instances, fresh);
        appliedPan.fill (0.0f);   // forces the pans to be applied on the next block
        currentKitName = kitName;
        availablePresets = std::move (presets);
        currentPresetIndex = 0;
    }

    for (auto* f : fresh)   // the previous kit
        tsf_close (f);
    return true;
}

bool SoundFontManager::setPreset (int presetIndex)
{
    const juce::ScopedLock sl (lock);
    if (presetIndex < 0 || presetIndex >= (int) availablePresets.size())
        return false;
    currentPresetIndex = presetIndex;
    for (auto* f : instances)
        if (f != nullptr)
            tsf_channel_set_presetindex (f, kDrumChannel, presetIndex);
    return true;
}

void SoundFontManager::prepare (double sampleRate, int maxBlockSize)
{
    const juce::ScopedLock sl (lock);
    currentSampleRate = sampleRate;
    scratch.assign ((size_t) maxBlockSize * 2, 0.0f);
    for (auto* f : instances)
        if (f != nullptr)
            tsf_set_output (f, TSF_STEREO_UNWEAVED, (int) sampleRate, 0.0f);
}

bool SoundFontManager::audible (int g) const
{
    bool anySolo = false;
    for (const auto& s : mixer)
        anySolo = anySolo || s.solo;
    const auto& s = mixer[(size_t) g];
    return ! s.mute && (! anySolo || s.solo);
}

void SoundFontManager::noteOn (int note, float velocity)
{
    const int g = groupForNote (note);
    const juce::ScopedLock sl (lock);
    if (auto* f = instances[(size_t) g]; f != nullptr && audible (g))
        tsf_channel_note_on (f, kDrumChannel, note, velocity);
}

void SoundFontManager::noteOff (int note)
{
    const juce::ScopedLock sl (lock);
    if (auto* f = instances[(size_t) groupForNote (note)])
        tsf_channel_note_off (f, kDrumChannel, note);
}

void SoundFontManager::allNotesOff()
{
    const juce::ScopedLock sl (lock);
    for (auto* f : instances)
        if (f != nullptr)
            tsf_note_off_all (f);
}

void SoundFontManager::render (juce::AudioBuffer<float>& out, int start, int num,
                               const std::array<int, NUM_GROUPS>& busChannels)
{
    const juce::ScopedLock sl (lock);
    if (num <= 0 || (size_t) num * 2 > scratch.size())
        return;

    const float master = masterGain;
    for (int g = 0; g < NUM_GROUPS; ++g)
    {
        auto* f = instances[(size_t) g];
        if (f == nullptr)
            continue;

        const float pan = mixer[(size_t) g].pan;
        if (pan != appliedPan[(size_t) g])
        {
            tsf_channel_set_pan (f, kDrumChannel, tsfPan (pan));
            appliedPan[(size_t) g] = pan;
        }

        const float target = audible (g) ? mixer[(size_t) g].gain * master : 0.0f;
        const float from = appliedGain[(size_t) g];
        appliedGain[(size_t) g] = target;
        if (tsf_active_voice_count (f) == 0)
            continue;

        tsf_render_float (f, scratch.data(), num, 0);   // unweaved: L[0..num), R[num..2num)
        for (int ch = 0; ch < 2; ++ch)
        {
            const float* src = scratch.data() + ch * num;
            out.addFromWithRamp (ch, start, src, num, from, target);
            if (const int bus = busChannels[(size_t) g]; bus >= 0)
            {
                out.copyFrom (bus + ch, start, src, num);
                out.applyGainRamp (bus + ch, start, num, from, target);
            }
        }
    }
}
