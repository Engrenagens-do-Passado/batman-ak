#pragma once
#include <HelenHook/ArkhamCaptionStyle.h>
#include <HelenHook/CaptionCue.h>
#include <HelenHook/CaptionFrame.h>
#include <windows.h>
#include "MovieClock.h"
#include "HudMatcher.h"
#include <variant>
#include <d3d11.h>
#include <wrl/client.h>

namespace helen::knight {
    /** @brief Create the overlay device before observing any frames so startup cannot skip movie time. */
    Microsoft::WRL::ComPtr<ID3D11Device> CreateOverlayDevice();

    /** @brief Render a premultiplied caption on the helper's own D3D11 target at the current client size. */
    CaptionFrame RenderOverlay(ID3D11Device& device, const CaptionCue& line, const ArkhamCaptionStyle& style, UINT width, UINT height);

    /** @brief Select either a fixed labeled sample or a movie clock with stable cue storage. */
    using Source = std::variant<CaptionCue, MovieClock>;

    /** @brief Follow only the foreground Knight executable at the requested path. Never take input focus. */
    void Follow(HWND window, Source& source, const ArkhamCaptionStyle& style, const wchar_t* executable,
                HudMatcher* gameplay = nullptr);
}
