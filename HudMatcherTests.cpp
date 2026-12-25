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

    /** @brief Compare two observations of each original strip to the exact imported wording in one locale. */
    void Verify(const wchar_t* database, const wchar_t* index, const wchar_t* capture, const char* locale) {
        helen::knight::HudMatcher matcher(database, index, locale);
        const auto tracks = helen::CaptionCatalog::ReadTriggered(database, "batman-arkham-knight", "steam-13250859", locale);
        std::ifstream input(capture, std::ios::binary);
        input.exceptions(std::ios::badbit | std::ios::failbit);
        std::vector<std::uint32_t> pixels(1280 * 37);
        std::vector<unsigned char> rgb(pixels.size() * 3);
        for (int frame = 0; frame < 91; ++frame) {
            input.read(reinterpret_cast<char*>(rgb.data()), rgb.size());
            for (size_t i = 0; i < pixels.size(); ++i) {
                pixels[i] = (rgb[3*i] << 16) | (rgb[3*i+1] << 8) | rgb[3*i+2];
            }
            matcher.Reset();
            if (matcher.Observe(pixels)) { throw std::runtime_error("Premature HUD cue"); }
            const helen::CaptionCue* cue = matcher.Observe(pixels);
            const int event = ExpectedEvent(frame);
            if (!event) {
                if (cue) { throw std::runtime_error("False match at " + std::to_string(frame)); }
                continue;
            }
            const auto& expected = tracks.at(L"dialogue:CityX_10_Ch1a.upk#" + std::to_wstring(event)).front();
            const bool officer = event == 871 || event == 879;
            if (!cue || cue->Text != expected.Text || !cue->Speaker ||
                cue->Speaker->Name != (officer ? L"Officer Owens" : L"Waitress") ||
                cue->Speaker->Rgb != (officer ? 0x9bcaffu : 0xffb4ddu) || matcher.Observe(pixels) != cue) {
                throw std::runtime_error("Incorrect HUD cue at " + std::to_string(frame));
            }
            if (event == 879) {
                // A centered but unrelated second row must not complete a partially visible sentence.
                std::copy_n(pixels.begin(), 1280 * 16, pixels.begin() + 1280 * 21);
                if (matcher.Observe(pixels) || matcher.Observe(pixels)) {
                    throw std::runtime_error("Incorrect continuation accepted");
                }
                std::fill(pixels.begin() + 1280 * 21, pixels.end(), 0);
                if (matcher.Observe(pixels) || matcher.Observe(pixels)) {
                    throw std::runtime_error("Incomplete two-line cue accepted");
                }
            }
            std::fill(pixels.begin(), pixels.end(), 0);
            if (matcher.Observe(pixels)) { throw std::runtime_error("Cue survived blank frame"); }
        }
        if (input.peek() != std::char_traits<char>::eof()) { throw std::runtime_error("Unexpected fixture length"); }
        try {
            matcher.Observe({});
            throw std::runtime_error("Empty strip accepted");
        } catch (const std::invalid_argument&) {
            std::cout << locale << " passed 91 HUD strips and invalid extent check\n";
        }
    }
}

/** @brief Replay a local unscaled RGB24 capture against the corresponding Knight catalog and index. */
int wmain(int argc, wchar_t** argv) {
    try {
        if (argc != 4) { throw std::invalid_argument("HudMatcherTests <catalog.db> <index.hkh> <double.rgb>"); }
        Verify(argv[1], argv[2], argv[3], "pt-BR");
        Verify(argv[1], argv[2], argv[3], "en");
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
