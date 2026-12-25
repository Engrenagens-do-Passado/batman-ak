#include "MovieClock.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <string_view>
#include <numeric>
#include <set>

namespace {
    using helen::knight::MovieClock;

    /** @brief Center and normalize luminance so range and brightness changes do not advance the clock. */
    bool Normalize(MovieClock::Grid& values) {
        const double mean = std::accumulate(values.begin(), values.end(), 0.0) / values.size();
        double energy = 0;
        for (double& cell : values) {
            cell -= mean;
            energy += cell * cell;
        }
        if (energy < 16.0 * values.size()) {
            values.fill(0);
            return false;
        }
        const double scale = 1.0 / std::sqrt(energy);
        for (double& cell : values) { cell *= scale; }
        return true;
    }

    /** @brief Read the bounded little-endian lengths of the Win64 fingerprint format. */
    std::uint32_t Length(std::ifstream& input, std::uint32_t maximum) {
        std::uint32_t value;
        input.read(reinterpret_cast<char*>(&value), sizeof(value));
        if (!value || value > maximum) { throw std::runtime_error("Invalid Knight movie index length"); }
        return value;
    }
}

helen::knight::MovieClock::MovieClock(const std::filesystem::path& index, CaptionCatalog::Tracks tracks)
    : Tracks(std::move(tracks)) {
    std::ifstream input(index, std::ios::binary);
    input.exceptions(std::ios::badbit | std::ios::failbit);
    char tag[4];
    input.read(tag, 4);
    if (std::string_view(tag, 4) != "HKM2" || Tracks.size() != 4) {
        throw std::runtime_error("Expected a Knight 13250859 movie index and four tracks");
    }
    std::set<std::wstring> seen;
    for (size_t i = 0; i < Tracks.size(); ++i) {
        const auto length = Length(input, 80);
        const auto count = Length(input, 8000);
        std::string name(length, '\0');
        input.read(name.data(), length);
        const auto movie = Tracks.find(std::wstring(name.begin(), name.end()));
        if (movie == Tracks.end() || movie->second.empty() || !seen.insert(movie->first).second) {
            throw std::runtime_error("Unmatched Knight movie index");
        }
        Movies.emplace(Frames.size(), movie);
        for (std::uint32_t frame = 0; frame < count; ++frame) {
            std::array<unsigned char, 352> bytes;
            input.read(reinterpret_cast<char*>(bytes.data()), bytes.size());
            Grid& grid = Frames.emplace_back();
            std::copy(bytes.begin(), bytes.end(), grid.begin());
            Normalize(grid);
        }
    }
    if (input.peek() != std::char_traits<char>::eof()) { throw std::runtime_error("Trailing Knight index bytes"); }
}

void helen::knight::MovieClock::Reset() {
    Last.reset();
    Confirmed = false;
}

const helen::CaptionCue* helen::knight::MovieClock::Observe(Grid picture) {
    if (!Normalize(picture)) { Reset(); return nullptr; }
    double best = 0;
    size_t selected = 0;
    std::vector<double> scores(Frames.size());
    for (size_t i = 0; i < Frames.size(); ++i) {
        const double score = std::inner_product(picture.begin(), picture.end(), Frames[i].begin(), 0.0);
        scores[i] = score;
        if (score > best) {
            selected = i;
            best = score;
        }
    }
    if (best < 0.96) { Reset(); return nullptr; }
    for (size_t i = 0; i < scores.size(); ++i) {
        if (scores[i] > best - 0.002 && (i + 15 < selected || selected + 15 < i ||
            std::prev(Movies.upper_bound(i)) != std::prev(Movies.upper_bound(selected)))) {
            Reset();
            return nullptr;
        }
    }
    const auto movie = std::prev(Movies.upper_bound(selected));
    const bool continuous = Last && *Last >= movie->first && *Last <= selected && selected <= *Last + 15;
    Confirmed = continuous && (Confirmed || selected > *Last);
    Last = selected;
    if (!Confirmed) { return nullptr; }
    const auto position = std::chrono::milliseconds((selected - movie->first) * 1001 / 30);
    const auto& cues = movie->second->second;
    for (const CaptionCue& cue : cues) {
        if (cue.Start > position) { break; }
        if (position < cue.End) { return &cue; }
    }
    return nullptr;
}
