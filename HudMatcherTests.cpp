#include "HudMatcher.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
    /** @brief Event references from the private 91-strip diner recording, including unrelated scenes. */
    int ExpectedEvent(int frame) {
        if (frame >= 46 && frame <= 48) { return 865; }
        if (frame >= 52 && frame <= 55) { return 868; }
        if (frame >= 56 && frame <= 57) { return 871; }
        if ((frame >= 58 && frame <= 63) || frame == 90) { return 876; }
        if (frame >= 64 && frame <= 70) { return 879; }
        if (frame >= 71 && frame <= 73) { return 884; }
        if (frame >= 76 && frame <= 79) { return 887; }
        return 0;
    }

    /** @brief Expected export for each frame of the second recording, sampled twice per second at 1080p. */
    int ExpectedFullHD(int frame) {
        if (frame >= 17 && frame <= 21) { return 865; }
        if (frame >= 25 && frame <= 29) { return 868; }
        if (frame >= 30 && frame <= 32) { return 871; }
        if (frame >= 33 && frame <= 41) { return 876; }
        if (frame >= 42 && frame <= 51) { return 879; }
        if (frame >= 52 && frame <= 57) { return 884; }
        if (frame >= 59 && frame <= 65) { return 887; }
        if (frame >= 102 && frame <= 117) { return 203; }
        if (frame >= 118 && frame <= 126) { return 333; }
        if (frame >= 164 && frame <= 172) { return 13583; }
        return 0;
    }

    /** @brief Compare two observations of each original strip to the exact imported wording in one locale. */
    void Verify(const wchar_t* database, const wchar_t* index, const wchar_t* capture, const char* locale, bool fullHD) {
        helen::knight::HudMatcher matcher(database, index, locale);
        const auto tracks = helen::CaptionCatalog::ReadTriggered(database, "batman-arkham-knight", "steam-13250859", locale);
        std::ifstream input(capture, std::ios::binary);
        input.exceptions(std::ios::badbit | std::ios::failbit);
        const int width = fullHD ? 1920 : 1280;
        const int height = fullHD ? 1080 : 720;
        const int frames = fullHD ? 173 : 91;
        const int rowPixels = width * (fullHD ? 24 : 16);
        std::vector<std::uint32_t> pixels(matcher.CaptureSize(width, height));
        std::vector<unsigned char> rgb(pixels.size() * 3);
        for (int frame = 0; frame < frames; ++frame) {
            input.read(reinterpret_cast<char*>(rgb.data()), rgb.size());
            for (size_t i = 0; i < pixels.size(); ++i) {
                pixels[i] = (rgb[3*i] << 16) | (rgb[3*i+1] << 8) | rgb[3*i+2];
            }
            matcher.Reset();
            if (matcher.Observe(pixels)) { throw std::runtime_error("Premature HUD cue"); }
            const helen::CaptionCue* cue = matcher.Observe(pixels);
            const int event = fullHD ? ExpectedFullHD(frame) : ExpectedEvent(frame);
            if (!event) {
                if (cue) { throw std::runtime_error("False match at " + std::to_string(frame)); }
                continue;
            }
            const auto& expected = tracks.at(L"dialogue:CityX_10_Ch1a.upk#" + std::to_wstring(event)).front();
            const bool officer = event == 871 || event == 879 || event == 333;
            const bool civilian = event == 203 || event == 13583;
            const auto* name = officer ? L"Officer Owens" : (civilian ? L"Civilian" : L"Waitress");
            const unsigned color = officer ? 0x9bcaffu : (civilian ? 0xa6f0b1u : 0xffb4ddu);
            if (!cue || cue->Text != expected.Text || !cue->Speaker ||
                cue->Speaker->Name != name ||
                cue->Speaker->Rgb != color || matcher.Observe(pixels) != cue) {
                throw std::runtime_error("Incorrect HUD cue at " + std::to_string(frame));
            }
            // 871 has two English exports despite an agreed translation. The others are unique.
            const std::wstring identity = event == 871 ? L"ambiguous" : L"dialogue:CityX_10_Ch1a.upk#" + std::to_wstring(event);
            if (cue->CatalogKey() != identity) { throw std::runtime_error("Incorrect catalog attribution"); }
            if (event == 879 || event == 203) {
                // A centered but unrelated second row must not complete a partially visible sentence.
                std::copy_n(pixels.begin(), rowPixels, pixels.end() - rowPixels);
                if (matcher.Observe(pixels) || matcher.Observe(pixels)) {
                    throw std::runtime_error("Incorrect continuation accepted");
                }
                std::fill(pixels.end() - rowPixels, pixels.end(), 0);
                if (matcher.Observe(pixels) || matcher.Observe(pixels)) {
                    throw std::runtime_error("Incomplete two-line cue accepted");
                }
            }
            std::fill(pixels.begin(), pixels.end(), 0);
            if (matcher.Observe(pixels)) { throw std::runtime_error("Cue survived blank frame"); }
        }
        if (input.peek() != std::char_traits<char>::eof()) { throw std::runtime_error("Unexpected fixture length"); }
        try {
            matcher.Observe(std::span(pixels).first(pixels.size() - 1));
            throw std::runtime_error("Truncated strip accepted");
        } catch (const std::invalid_argument&) {
            std::cout << locale << " passed " << frames << " HUD strips and invalid extent check\n";
        }
    }
}

/** @brief Replay a local unscaled RGB24 capture against the corresponding Knight catalog and index. */
int wmain(int argc, wchar_t** argv) {
    try {
        if (argc != 4 && argc != 5) { throw std::invalid_argument("HudMatcherTests <catalog.db> <index.hkh> <double.rgb> [diner1080.rgb]"); }
        using helen::knight::HudMatcher;
        static_assert(HudMatcher::Top(720) == 624 && HudMatcher::Top(1080) == 936);
        static_assert(HudMatcher::CaptureSize(1280, 1080) == 0 && HudMatcher::CaptureSize(1920, 720) == 0);
        for (const char* locale : {"pt-BR", "en"}) {
            Verify(argv[1], argv[2], argv[3], locale, false);
            if (argc == 5) { Verify(argv[1], argv[2], argv[4], locale, true); }
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
