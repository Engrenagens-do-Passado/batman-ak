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
        /** @brief Inspect the 1280 by 37 BGRA strip covering two rows beginning at y=624 in an unscaled 720p game client. */
        const CaptionCue* Observe(std::span<const std::uint32_t> pixels);
        /** @brief Require a new pair of confirmed matches after a pause, resize, movie or loss of focus. */
        void Reset() { Pending = nullptr; }
    };
}
