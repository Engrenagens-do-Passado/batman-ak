#pragma once
#include <HelenHook/CaptionCatalog.h>
#include <array>
#include <cstdint>
#include <optional>

namespace helen::knight {
    /** @brief Derive movie time from consecutive matching video frames, never from process uptime. */
    class MovieClock final {
    public:
        /** @brief Upper grid rows omit the original captions and the helper panel. */
        using Grid = std::array<double, 32 * 11>;

    private:
        /** @brief Authored intervals kept alive for the duration of playback. */
        CaptionCatalog::Tracks Tracks;
        /** @brief Zero-mean, unit-norm video samples in display order. */
        std::vector<Grid> Frames;
        /** @brief First sample of each movie maps to its immutable catalog entry. */
        std::map<size_t, CaptionCatalog::Tracks::const_iterator> Movies;
        /** @brief Last reliable frame, including the first frame before confirmation. */
        std::optional<size_t> Last;
        /** @brief Suppress isolated hits, particularly on fades and menu backgrounds. */
        bool Confirmed = false;

    public:
        /** @brief Require a matching local index and language-specific timed catalog. */
        MovieClock(const std::filesystem::path& index, CaptionCatalog::Tracks tracks);
        /** @brief Expose stable, read-only cue addresses for pre-rendering before the first movie. */
        const CaptionCatalog::Tracks& Catalog() const noexcept { return Tracks; }
        /** @brief Resolve the currently displayed cue, or return null when the picture is ambiguous or silent. */
        const CaptionCue* Observe(Grid picture);
        /** @brief Drop all continuity constraints when the window loses focus. */
        void Reset();
    };
}
