#pragma once
#include "HudPattern.h"
#include <HelenHook/CaptionCatalog.h>
#include <span>

namespace helen::knight {
    /** @brief Match both parts of a centered Knight subtitle or leave the native English HUD untouched. */
    class HudMatcher final {
        /** @brief Display names extracted exclusively from the original English name table. */
        std::vector<HudPattern> Labels;
        /** @brief Candidates bucketed by rounded-up pixel length for a bounded scan of the matching region. */
        std::map<int, std::vector<HudPattern>> Bodies;
        /** @brief Localized text from the same catalog from which the recognition index was generated. */
        CaptionCatalog::Tracks Tracks;
        /** @brief Keep returned cues stable across consecutive frames and speaker changes. */
        std::map<std::wstring, CaptionCue> Seen;
        /** @brief Prior match must repeat before a replacement becomes visible. */
        const CaptionCue* Pending = nullptr;

    public:
        /** @brief Reject foreign or incomplete catalogs and unrecognized index layouts. */
        HudMatcher(const std::filesystem::path& database, const std::filesystem::path& index, const char* locale);
        /** @brief Return the first HUD row at the verified vertical inset in a supported game client. */
        static constexpr int Top(int height) { return height * 13 / 15; }
        /** @brief Number of contiguous native pixels needed by Observe. Zero disables unsupported layouts. */
        static constexpr size_t CaptureSize(int width, int height) {
            if (width == 1280 && height == 720) { return 1280 * 37; }
            if (width == 1920 && height == 1080) { return 1920 * 55; }
            return 0;
        }
        /** @brief Inspect two native BGRA rows in the layout selected by the strip extent. */
        const CaptionCue* Observe(std::span<const std::uint32_t> pixels);
        /** @brief Require a new pair of confirmed matches after a pause, resize, movie or loss of focus. */
        void Reset() { Pending = nullptr; }
    };
}
