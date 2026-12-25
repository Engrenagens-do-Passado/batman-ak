#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace helen::knight {
    /** @brief Private English glyph signature, with two subpixel positions and an independent nominal advance. */
    struct HudPattern {
        /** @brief English display name or representative catalog ID, never a voice preset. */
        std::wstring Key;
        /** @brief Exact linear advance in native 720p HUD pixels before pixel alignment. */
        double Advance;
        /** @brief Sixteen binary vertical samples per column, at phases zero and one half. */
        std::array<std::vector<std::uint16_t>, 2> Columns;
    };
}
