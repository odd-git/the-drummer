#include "DrummerStyle.h"
#include <map>

namespace
{
    int posKey (float pos) { return juce::roundToInt (pos * 48.0f); }   // 1/48 of a beat: 16ths and triplets

    // [[pos, note, vel, dt(, importance)], ...]; importance from the variation's
    // table when the hit carries none. Hits before the bar (pickups) are dropped.
    StyleBar parseBar (const juce::var& bar, const std::map<std::pair<int, int>, float>* importance)
    {
        StyleBar out;
        if (auto* hits = bar.getArray())
            for (const auto& h : *hits)
            {
                auto* a = h.getArray();
                if (a == nullptr || a->size() < 4 || (float) (*a)[0] < 0.0f)
                    continue;
                StyleHit hit { (float) (*a)[0], (juce::uint8) (int) (*a)[1], (juce::uint8) (int) (*a)[2], (float) (*a)[3], 0.0f };
                if (a->size() > 4)
                    hit.importance = (float) (*a)[4];
                else if (importance != nullptr)
                    if (auto it = importance->find ({ posKey (hit.pos), hit.note }); it != importance->end())
                        hit.importance = it->second;
                out.push_back (hit);
            }
        return out;
    }

    std::vector<Variation> parseRow (const juce::var& row)
    {
        std::vector<Variation> out;
        if (auto* vars = row.getArray())
            for (const auto& v : *vars)
            {
                std::map<std::pair<int, int>, float> importance;
                if (auto* imp = v["importance"].getArray())
                    for (const auto& e : *imp)
                        if (e.size() >= 3)
                            importance[{ posKey ((float) e[0]), (int) e[1] }] = (float) e[2];
                Variation variation;
                if (auto* bars = v["bars"].getArray())
                    for (const auto& b : *bars)
                        variation.bars.push_back (parseBar (b, &importance));
                if (! variation.bars.empty())
                    out.push_back (std::move (variation));
            }
        return out;
    }

    int hitsFrom (const StyleBar& bar, float pos)
    {
        return (int) std::count_if (bar.begin(), bar.end(), [pos] (const StyleHit& h) { return h.pos >= pos; });
    }
}

const juce::StringArray& DrummerLibrary::genres()
{
    static const juce::StringArray g { "Rock", "Songwriter", "R&B", "Hip Hop", "Jazz", "Latin", "Electronic" };
    return g;
}

void DrummerLibrary::load (const juce::File& dir)
{
    list.clear();
    for (const auto& file : dir.findChildFiles (juce::File::findFiles, false, "*.json"))
    {
        const auto json = juce::JSON::parse (file);
        if (file.getFileNameWithoutExtension() == "percussion")
        {
            const char* names[] = { "tambourine", "shaker", "clap" };
            for (size_t k = 0; k < 3; ++k)
                if (auto* bars = json[names[k]].getArray())
                    for (const auto& b : *bars)
                        perc.layers[k].push_back (parseBar (b, nullptr));
            continue;
        }
        if ((int) json["format"] != 1)
            continue;

        DrummerStyle s;
        s.id = json["id"].toString();
        s.name = json["name"].toString();
        s.genre = json["genre"].toString();
        s.description = json["description"].toString();
        s.kit = json["kit"].toString();
        if (json["tempo"].size() >= 2)
            s.tempo = (int) json["tempo"][1];
        s.rows[DrummerStyle::kickSnare] = parseRow (json["rows"]["kickSnare"]);
        s.rows[DrummerStyle::hihat] = parseRow (json["rows"]["hihat"]);
        s.rows[DrummerStyle::ride] = parseRow (json["rows"]["ride"]);
        if (auto* fills = json["fills"].getArray())
            for (const auto& f : *fills)
                s.fills.push_back (parseBar (f, nullptr));
        if (auto* presets = json["presets"].getArray())
            s.presets = *presets;

        // fills that still say something when only their last 1, 2 or 4 beats play
        const int beats[] = { 1, 2, 4 };
        for (size_t k = 0; k < 3; ++k)
        {
            const float from = 4.0f - (float) beats[k];
            auto& pool = s.fillsByBeats[k];
            for (int i = 0; i < (int) s.fills.size(); ++i)
                if (hitsFrom (s.fills[(size_t) i], from) >= beats[k] + 1)
                    pool.push_back (i);
            std::stable_sort (pool.begin(), pool.end(), [&] (int a, int b)
                              { return hitsFrom (s.fills[(size_t) a], from) < hitsFrom (s.fills[(size_t) b], from); });
        }

        if (s.id.isNotEmpty() && ! s.rows[DrummerStyle::kickSnare].empty() && ! s.rows[DrummerStyle::hihat].empty())
            list.push_back (std::move (s));
    }

    std::sort (list.begin(), list.end(), [] (const DrummerStyle& a, const DrummerStyle& b)
    {
        const int ga = genres().indexOf (a.genre), gb = genres().indexOf (b.genre);
        return ga != gb ? ga < gb : a.id < b.id;
    });
}

const DrummerStyle* DrummerLibrary::find (const juce::String& id) const
{
    for (const auto& s : list)
        if (s.id == id)
            return &s;
    return nullptr;
}
