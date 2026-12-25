#include "HudMatcher.h"
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <fstream>
#include <memory>
#include <stdexcept>

#pragma comment(lib, "bcrypt.lib")

namespace {
    using helen::knight::HudPattern;
    /** @brief The verified game layout is exactly 1280 pixels wide. */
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

    /** @brief Compare foreground coverage with a symmetric penalty for missing and additional strokes. */
    double Score(const Strip& strip, const HudPattern& pattern, double x) {
        const int half = static_cast<int>(std::round(2 * x));
        if (half < 0) { return 0; }
        const auto& phase = pattern.Columns[half % 2];
        const size_t start = half / 2;
        if (start + phase.size() > strip.size()) { return 0; }
        int matches = 0, total = 0;
        for (size_t i = 0; i < phase.size(); ++i) {
            const unsigned mask = phase[i], actual = strip[start + i];
            matches += std::popcount(mask & actual);
            total += std::popcount(mask) + std::popcount(actual);
        }
        return total ? 2.0 * matches / total : 0;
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
    for (int i = 0; i < names; ++i) { Labels.push_back(Pattern(input, 320)); }
    for (int i = 0; i < events; ++i) {
        HudPattern pattern = Pattern(input, 770);
        if (!pattern.Key.starts_with(L"dialogue:") || Tracks.at(pattern.Key).size() != 1) {
            throw std::runtime_error("Missing single-line Knight dialogue");
        }
        Bodies[static_cast<int>(pattern.Columns.front().size())].push_back(std::move(pattern));
    }
    if (input.peek() != std::char_traits<char>::eof()) { throw std::runtime_error("Trailing HUD index data"); }
}

const helen::CaptionCue* helen::knight::HudMatcher::Observe(std::span<const std::uint32_t> pixels) {
    if (pixels.size() != 1280 * 16) { throw std::invalid_argument("Wrong HUD strip extent"); }
    Strip strip{};
    for (size_t i = 0; i < pixels.size(); ++i) {
        const auto color = pixels[i];
        const unsigned r = (color >> 16) & 255, g = (color >> 8) & 255, b = color & 255;
        const auto low = std::min({r,g,b});
        if (low >= 154 && std::max({r,g,b}) - low < 55) {
            strip[i % 1280] |= static_cast<std::uint16_t>(1u << (i / 1280));
        }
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
                 bucket != Bodies.end() && bucket->first <= estimate + 8; ++bucket) {
                for (const HudPattern& candidate : bucket->second) {
                    const double start = (1280 - label.Advance - candidate.Advance) / 2;
                    // Scaleform can snap the entire run to an adjacent half-pixel boundary.
                    double score = 0;
                    for (const double offset : {-0.5, 0.0, 0.5}) {
                        const double a = Score(strip, label, start + offset);
                        if (a < 0.73) { continue; }
                        const double b = Score(strip, candidate, start + label.Advance + offset);
                        if (b >= 0.73) { score = std::max(score, (a + b) * 0.5); }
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
