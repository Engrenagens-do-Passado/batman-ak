#include "HudMatcher.h"
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <unordered_map>

#pragma comment(lib, "bcrypt.lib")

namespace {
    using helen::knight::HudPattern;
    /** @brief The HKH1 catalog uses 1280 reference columns at both native resolutions. */
    using Strip = std::array<std::uint16_t,1280>;

    /** @brief Reject indices generated against any other local catalog, including edited wording. */
    void VerifyCatalog(const std::filesystem::path& database, std::ifstream& index) {
        std::array<unsigned char,32> expected{}, digest{};
        index.read(reinterpret_cast<char*>(expected.data()), expected.size());
        BCRYPT_HASH_HANDLE raw = nullptr;
        if (BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &raw, nullptr, 0, nullptr, 0, 0) < 0) {
            throw std::runtime_error("Cannot initialize Knight catalog hash");
        }
        std::unique_ptr<void, decltype(&BCryptDestroyHash)> hash(raw, BCryptDestroyHash);
        std::ifstream input(database, std::ios::binary);
        if (!input) { throw std::runtime_error("Missing Knight database"); }
        std::vector<unsigned char> block(1 << 20);
        while (input) {
            input.read(reinterpret_cast<char*>(block.data()), block.size());
            if (input.gcount() && BCryptHashData(raw, block.data(), static_cast<ULONG>(input.gcount()), 0) < 0) {
                throw std::runtime_error("Failed to hash Knight catalog");
            }
        }
        if (input.bad() || BCryptFinishHash(raw, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0 || digest != expected) {
            throw std::runtime_error("Knight HUD index and database do not match");
        }
    }

    /** @brief The C# writer emits fixed-width little-endian counts with a nonempty body. */
    int Count(std::ifstream& input, int limit) {
        int value;
        input.read(reinterpret_cast<char*>(&value), 4);
        if (value < 1 || value > limit) { throw std::runtime_error("Invalid Knight HUD index count"); }
        return value;
    }

    /** @brief Validate and decode one signature without interpreting the underlying localized text. */
    HudPattern Pattern(std::ifstream& input, int limit) {
        const int length = Count(input, 512);
        std::string key(length, '\0');
        input.read(key.data(), length);
        HudPattern pattern;
        pattern.Key.resize(length);
        const int units = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, key.data(), length, pattern.Key.data(), length);
        if (!units || key.find('\0') != std::string::npos) { throw std::runtime_error("Invalid HUD key"); }
        pattern.Key.resize(units);
        input.read(reinterpret_cast<char*>(&pattern.Advance), 8);
        if (!(pattern.Advance >= 12 && pattern.Advance <= limit)) { throw std::runtime_error("Invalid HUD width"); }
        for (auto& phase : pattern.Columns) {
            phase.resize(static_cast<size_t>(std::ceil(pattern.Advance)));
            input.read(reinterpret_cast<char*>(phase.data()), phase.size() * 2);
        }
        return pattern;
    }

    /** @brief Dice similarity for a run of columns at one horizontal pixel position. */
    double Compare(const Strip& strip, std::span<const std::uint16_t> phase, size_t start) {
        if (start + phase.size() > strip.size()) { return 0; }
        int matches = 0, total = 0;
        for (size_t i = 0; i < phase.size(); ++i) {
            const unsigned mask = phase[i], actual = strip[start + i];
            matches += std::popcount(mask & actual);
            total += std::popcount(mask) + std::popcount(actual);
        }
        return total ? 2.0 * matches / total : 0;
    }

    /** @brief Compare foreground coverage with a symmetric penalty for missing and additional strokes. */
    double Score(const Strip& strip, const HudPattern& pattern, double x) {
        const int half = static_cast<int>(std::round(2 * x));
        if (half < 0) { return 0; }
        const auto& phase = pattern.Columns[half % 2];
        const size_t start = half / 2;
        return Compare(strip, phase, start);
    }

    /** @brief Average a 1.5 by 1.5 pixel footprint in integer thirds, without mixing color channels. */
    std::uint32_t AreaColor(std::uint32_t corner, std::uint32_t horizontal, std::uint32_t vertical, std::uint32_t center) {
        std::uint32_t result = 0;
        for (int shift : {0, 8, 16}) {
            const unsigned sum = 4 * ((corner >> shift) & 255) + 2 * ((horizontal >> shift) & 255)
                               + 2 * ((vertical >> shift) & 255) + ((center >> shift) & 255);
            result |= ((sum + 4) / 9) << shift;
        }
        return result;
    }

    /** @brief Convert each 3 by 3 block into 2 by 2 catalog pixels, keeping the original glyph alignment. */
    void ReduceRow(std::span<const std::uint32_t> source, std::span<std::uint32_t> destination) {
        for (int y = 0; y < 16; ++y) {
            const int outerY = 3 * (y / 2) + 2 * (y % 2);
            const int midY = 3 * (y / 2) + 1;
            for (int x = 0; x < 1280; ++x) {
                const int outerX = 3 * (x / 2) + 2 * (x % 2);
                const int midX = 3 * (x / 2) + 1;
                destination[y * 1280 + x] = AreaColor(
                    source[outerY * 1920 + outerX], source[outerY * 1920 + midX],
                    source[midY * 1920 + outerX], source[midY * 1920 + midX]);
            }
        }
    }

    /** @brief Extract the near-white strokes for one native subtitle row, ignoring the interline gap. */
    Strip Strokes(std::span<const std::uint32_t> pixels, unsigned minimum) {
        Strip strip{};
        for (size_t i = 0; i < pixels.size(); ++i) {
            const std::uint32_t color = pixels[i];
            const unsigned r = (color >> 16) & 255, g = (color >> 8) & 255, b = color & 255;
            const unsigned low = std::min({r,g,b});
            if (low >= minimum && std::max({r,g,b}) - low < 55) {
                strip[i % 1280] |= static_cast<std::uint16_t>(1u << (i / 1280));
            }
        }
        return strip;
    }

    /** @brief Check both independently centered lines of one catalog string. Never compose separate events. */
    double WrappedScore(const Strip& top, const Strip& bottom, const HudPattern& label,
                        const HudPattern& body, int x, int estimate) {
        const int length = static_cast<int>(body.Columns.front().size());
        double best = 0;
        // The English space disappears on wrap. Only split across blank columns in both phases.
        for (int split = std::max(24, estimate - 2); split <= std::min(length - 24, estimate + 7); ++split) {
            bool gap = true;
            for (int col = split - 1; col <= split + 1; ++col) {
                if (body.Columns[0][col] || body.Columns[1][col]) { gap = false; break; }
            }
            if (!gap) { continue; }
            const int remainder = length - split - 1;
            const int lowerX = (1280 - remainder) / 2;
            double tail = 0;
            for (int origin = lowerX - 1; origin <= lowerX + 1; ++origin) {
                for (const auto& phase : body.Columns) {
                    tail = std::max(tail, Compare(bottom, std::span(phase).subspan(split + 1), origin));
                }
            }
            if (tail < 0.80) { continue; }
            for (int shift = -6; shift <= 1; ++shift) {
                const double start = x + shift * 0.5;
                const double speaker = Score(top, label, start);
                if (speaker < 0.78) { continue; }
                const int half = static_cast<int>(std::round((start + label.Advance) * 2));
                const double head = Compare(top, std::span(body.Columns[half % 2]).first(split - 1), half / 2);
                if (head >= 0.80) { best = std::max(best, (speaker + head + tail) / 3); }
            }
        }
        return best;
    }

    /** @brief HKH1 stores a representative export. Only a unique English body identifies a single candidate. */
    void CheckIdentities(helen::CaptionCatalog::Tracks& target, const helen::CaptionCatalog::Tracks& english) {
        std::unordered_map<std::wstring_view, size_t> occurrences;
        for (const auto& entry : english) {
            if (entry.second.size() != 1) { throw std::runtime_error("Expected single Knight HUD phrase"); }
            ++occurrences[entry.second.front().Text];
        }
        for (auto& entry : target) {
            const auto source = english.find(entry.first);
            if (source == english.end() || occurrences.at(source->second.front().Text) != 1) {
                for (auto& cue : entry.second) { cue.CatalogEvent.reset(); }
            }
        }
    }

    /** @brief Assign a repeatable presentation color only after the HUD itself identifies the speaker. */
    std::uint32_t Accent(const std::wstring& name) {
        constexpr std::array<std::uint32_t,7> colors{0x7de3ff,0xffb4dd,0xffdb81,0xa6f0b1,0xcab9ff,0xffb186,0x9bcaff};
        size_t index = 0;
        for (wchar_t ch : name) { index = (index * 37 + ch) % colors.size(); }
        return colors[index];
    }
}

helen::knight::HudMatcher::HudMatcher(const std::filesystem::path& database,
                                      const std::filesystem::path& index, const char* locale) {
    std::ifstream input(index, std::ios::binary);
    input.exceptions(std::ios::badbit | std::ios::failbit);
    char tag[4];
    input.read(tag, sizeof(tag));
    if (std::string_view(tag,4) != "HKH1") { throw std::runtime_error("Invalid Knight HUD index"); }
    VerifyCatalog(database, input);
    const int names = Count(input, 512);
    const int events = Count(input, 80000);
    Tracks = CaptionCatalog::ReadTriggered(database, "batman-arkham-knight", "steam-13250859", locale);
    if (std::string_view(locale) == "en") {
        CheckIdentities(Tracks, Tracks);
    } else {
        CheckIdentities(Tracks, CaptionCatalog::ReadTriggered(database, "batman-arkham-knight", "steam-13250859", "en"));
    }
    for (int i = 0; i < names; ++i) { Labels.push_back(Pattern(input, 320)); }
    for (int i = 0; i < events; ++i) {
        HudPattern pattern = Pattern(input, 770);
        if (!pattern.Key.starts_with(L"dialogue:") || Tracks.at(pattern.Key).size() != 1) {
            throw std::runtime_error("Missing single-cue Knight dialogue");
        }
        Bodies[static_cast<int>(pattern.Columns.front().size())].push_back(std::move(pattern));
    }
    if (input.peek() != std::char_traits<char>::eof()) { throw std::runtime_error("Trailing HUD index data"); }
}

const helen::CaptionCue* helen::knight::HudMatcher::Observe(std::span<const std::uint32_t> pixels) {
    constexpr size_t row = 1280 * 16;
    constexpr size_t separation = 1280 * 21;
    std::array<std::uint32_t, 2 * row> reduced;
    if (pixels.size() == CaptureSize(1920, 1080)) {
        // Scaleform places the two rows at y=936 and y=967. Scaling the gap would shift the lower glyphs.
        ReduceRow(pixels.first(1920 * 24), std::span(reduced).first(row));
        ReduceRow(pixels.last(1920 * 24), std::span(reduced).last(row));
        pixels = reduced;
    } else if (pixels.size() != row + separation) {
        throw std::invalid_argument("Wrong HUD strip extent");
    }
    const Strip strip = Strokes(pixels.first(row), 154);
    // Short continuations are sensitive to bright backgrounds between glyphs.
    // Separate the white letter cores from highlights without relaxing the match threshold.
    const Strip bottom = Strokes(pixels.last(row), 190);
    // The continuation starts after a margin and ends near the reflected edge.
    std::array<bool, 771> widths{};
    for (int left = 380; left <= 630; ++left) {
        if (!bottom[left] || bottom[left-1] || bottom[left-2] || bottom[left-3] || bottom[left-4]) { continue; }
        if (std::none_of(bottom.begin()+1274-left, bottom.begin()+1286-left, [](auto col) { return col != 0; })) { continue; }
        const int width = 1280 - 2 * left;
        std::fill(widths.begin() + width - 5, widths.begin() + width + 14, true);
    }
    const HudPattern* speaker = nullptr;
    const HudPattern* body = nullptr;
    double best = 0, competing = 0;
    for (int x = 94; x < 628; ++x) {
        if (!strip[x] || strip[x-1] || strip[x-2] || strip[x-3] || strip[x-4]) { continue; }
        if (std::none_of(strip.begin()+1274-x, strip.begin()+1286-x, [](auto col) { return col != 0; })) { continue; }
        for (const HudPattern& label : Labels) {
            double prefix = 0;
            for (int shift = -6; shift <= 1; ++shift) {
                prefix = std::max(prefix, Score(strip,label,x + shift * 0.5));
            }
            if (prefix < 0.73) { continue; }
            const int estimate = static_cast<int>(1280 - 2 * x - label.Advance);
            for (auto bucket = Bodies.lower_bound(estimate - 1);
                 bucket != Bodies.end() && bucket->first <= estimate + 530; ++bucket) {
                const int extra = bucket->first - estimate;
                const bool wrapped = extra > 8;
                if (wrapped && (estimate < 24 || !widths[extra])) { continue; }
                for (const HudPattern& candidate : bucket->second) {
                    double score = 0;
                    if (wrapped) {
                        score = WrappedScore(strip, bottom, label, candidate, x, estimate);
                    } else {
                        const double start = (1280 - label.Advance - candidate.Advance) / 2;
                        // Scaleform can snap the entire run to an adjacent half-pixel boundary.
                        for (const double offset : {-0.5, 0.0, 0.5}) {
                            const double a = Score(strip, label, start + offset);
                            if (a < 0.73) { continue; }
                            const double b = Score(strip, candidate, start + label.Advance + offset);
                            if (b >= 0.73) { score = std::max(score, (a + b) * 0.5); }
                        }
                    }
                    if (score == 0) { continue; }
                    if (&candidate == body && &label == speaker) { continue; }
                    if (score > best) {
                        competing = best;
                        best = score;
                        speaker = &label;
                        body = &candidate;
                    } else {
                        competing = std::max(competing, score);
                    }
                }
            }
        }
    }
    if (!body || best < 0.79 || best - competing < 0.045) { Reset(); return nullptr; }
    const std::wstring identity = body->Key + L"\n" + speaker->Key;
    auto entry = Seen.try_emplace(identity, Tracks.at(body->Key).front());
    CaptionCue& line = entry.first->second;
    if (entry.second) { line.Speaker = CaptionSpeaker{speaker->Key, Accent(speaker->Key)}; }
    if (Pending == &line) { return &line; }
    Pending = &line;
    return nullptr;
}
