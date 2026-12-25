#include "KnightOverlay.h"
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <system_error>

#pragma comment(lib, "gdi32.lib")

namespace {
    /** @brief Propagate Win32 diagnostics to the console without affecting the game. */
    void Require(BOOL result, const char* operation) {
        if (!result) { throw std::system_error(GetLastError(), std::system_category(), operation); }
    }

    /** @brief Only bind a visible foreground window owned by the exact isolated game executable. */
    bool IsKnight(HWND candidate, const std::filesystem::path& expected) {
        if (!candidate || !IsWindowVisible(candidate) || IsIconic(candidate)) { return false; }
        DWORD pid = 0;
        if (!GetWindowThreadProcessId(candidate, &pid)) { return false; }
        std::unique_ptr<void, decltype(&CloseHandle)> process(
            OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid), CloseHandle);
        if (!process) { return false; }
        wchar_t file[32768];
        DWORD length = static_cast<DWORD>(std::size(file));
        return QueryFullProcessImageNameW(process.get(), 0, file, &length) &&
            _wcsicmp(file, expected.c_str()) == 0;
    }

    /** @brief Read the movie grid and, only on request, the native gameplay strip from the bound client. */
    helen::knight::MovieClock::Grid Picture(HWND game, LONG width, LONG height,
                                            std::span<std::uint32_t> hud) {
        const LONG topRow = helen::knight::HudMatcher::Top(height);
        const LONG rows = hud.empty() ? height * 11 / 18 : topRow + static_cast<LONG>(hud.size() / width);
        const auto release = [game](HDC dc) { ReleaseDC(game, dc); };
        std::unique_ptr<std::remove_pointer_t<HDC>, decltype(release)> source(GetDC(game), release);
        Require(source != nullptr, "GetDC game");
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -rows;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void* pixels = nullptr;
        std::unique_ptr<std::remove_pointer_t<HBITMAP>, decltype(&DeleteObject)> bitmap(
            CreateDIBSection(source.get(), &info, DIB_RGB_COLORS, &pixels, nullptr, 0), DeleteObject);
        Require(bitmap && pixels, "Create movie sample");
        std::unique_ptr<std::remove_pointer_t<HDC>, decltype(&DeleteDC)> dc(CreateCompatibleDC(source.get()), DeleteDC);
        Require(dc != nullptr, "Create sample DC");
        HGDIOBJ previous = SelectObject(dc.get(), bitmap.get());
        Require(previous != nullptr, "Select movie sample");
        Require(BitBlt(dc.get(), 0, 0, width, rows, source.get(), 0, 0, SRCCOPY), "Capture Knight client");
        Require(GdiFlush(), "Flush sample");
        Require(SelectObject(dc.get(), previous) != nullptr, "Restore sample");
        const auto data = static_cast<const std::uint32_t*>(pixels);
        if (!hud.empty()) {
            std::copy_n(data + topRow * width, hud.size(), hud.begin());
        }
        helen::knight::MovieClock::Grid grid{};
        for (LONG y = 0; y < 11; ++y) {
            for (LONG x = 0; x < 32; ++x) {
                const LONG left = width * x / 32;
                const LONG right = width * (x + 1) / 32;
                const LONG top = height * y / 18;
                const LONG bottom = height * (y + 1) / 18;
                double sum = 0;
                for (LONG py = top; py < bottom; ++py) {
                    for (LONG px = left; px < right; ++px) {
                        const std::uint32_t color = data[py * width + px];
                        sum += 0.299 * ((color >> 16) & 255) + 0.587 * ((color >> 8) & 255) + 0.114 * (color & 255);
                    }
                }
                grid[y * 32 + x] = sum / ((right - left) * (bottom - top));
            }
        }
        return grid;
    }


    /** @brief Hand a premultiplied top-down image to the desktop compositor. The preview path never samples game pixels. */
    void Publish(HWND window, POINT position, const helen::CaptionFrame& frame) {
        std::unique_ptr<std::remove_pointer_t<HDC>, decltype(&DeleteDC)> dc(CreateCompatibleDC(nullptr), DeleteDC);
        Require(dc != nullptr, "CreateCompatibleDC");
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = static_cast<LONG>(frame.Width);
        info.bmiHeader.biHeight = -static_cast<LONG>(frame.Height);
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void* bytes = nullptr;
        std::unique_ptr<std::remove_pointer_t<HBITMAP>, decltype(&DeleteObject)> bitmap(
            CreateDIBSection(dc.get(), &info, DIB_RGB_COLORS, &bytes, nullptr, 0), DeleteObject);
        Require(bitmap && bytes, "CreateDIBSection");
        std::memcpy(bytes, frame.Pixels.data(), frame.Pixels.size() * sizeof(std::uint32_t));
        POINT origin{};
        SIZE size{static_cast<LONG>(frame.Width), static_cast<LONG>(frame.Height)};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        HGDIOBJ previous = SelectObject(dc.get(), bitmap.get());
        Require(previous != nullptr, "SelectObject");
        const BOOL submitted = UpdateLayeredWindow(window, nullptr, &position, &size, dc.get(),
                                                   &origin, 0, &blend, ULW_ALPHA);
        const DWORD status = GetLastError();
        Require(SelectObject(dc.get(), previous) != nullptr, "Restore bitmap");
        if (!submitted) { throw std::system_error(status, std::system_category(), "UpdateLayeredWindow"); }
    }
}

void helen::knight::Follow(HWND window, Source& source, const ArkhamCaptionStyle& style,
                           const wchar_t* executable, HudMatcher* gameplay) {
    const auto expected = std::filesystem::absolute(executable).lexically_normal();
    if (expected.filename() != L"BatmanAK.exe" || !std::filesystem::is_regular_file(expected)) {
        throw std::invalid_argument("Expected the isolated path to BatmanAK.exe");
    }
    const ULONGLONG deadline = GetTickCount64() + 120000;
    HWND game = nullptr;
    RECT previous{};
    std::map<const CaptionCue*, CaptionFrame> panels;
    SIZE prepared{};
    const auto device = CreateOverlayDevice();
    auto* clock = std::get_if<MovieClock>(&source);
    std::vector<std::uint32_t> hud;
    const CaptionCue* lastDialogue = nullptr;
    const CaptionCue* displayed = nullptr;
    bool visible = false;
    if (gameplay) { std::cout << "Knight gameplay matcher ready" << std::endl; }
    if (clock) { std::cout << "Knight movie clock ready" << std::endl; }
    MSG message{};
    while (true) {
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT || message.message == WM_CLOSE) { return; }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        // Wine can dispatch WM_CLOSE synchronously from inside PeekMessage.
        if (!IsWindow(window) || (game && !IsWindow(game))) { return; }
        const HWND foreground = GetForegroundWindow();
        RECT client{};
        if ((!game || foreground == game) && IsKnight(foreground, expected) &&
            GetClientRect(foreground, &client) && client.right >= 640 && client.bottom >= 360) {
            game = foreground;
            POINT corner{};
            Require(ClientToScreen(game, &corner), "ClientToScreen");
            OffsetRect(&client, corner.x, corner.y);
            const LONG width = client.right - client.left;
            const LONG height = client.bottom - client.top;
            if (prepared.cx != width || prepared.cy != height) {
                panels.clear();
                lastDialogue = nullptr;
                if (gameplay) {
                    gameplay->Reset();
                    hud.resize(HudMatcher::CaptureSize(width, height));
                    if (hud.empty()) { std::cerr << "Knight gameplay requires a 1280x720 or 1920x1080 client" << std::endl; }
                }
                if (clock) {
                    for (const auto& track : clock->Catalog()) {
                        for (const CaptionCue& cue : track.second) {
                            panels.emplace(&cue, RenderOverlay(*device.Get(), cue, style, width, height));
                        }
                    }
                    clock->Reset();
                    std::cout << "Knight prepared " << panels.size() << " movie cues" << std::endl;
                } else {
                    const CaptionCue& sample = std::get<CaptionCue>(source);
                    panels.emplace(&sample, RenderOverlay(*device.Get(), sample, style, width, height));
                }
                prepared = {width, height};
                if (!IsWindow(window) || GetForegroundWindow() != game) { continue; }
            }
            const CaptionCue* line = clock ? clock->Observe(Picture(game, width, height, hud)) : &std::get<CaptionCue>(source);
            bool dialogue = false;
            if (gameplay && !hud.empty()) {
                if (line) {
                    gameplay->Reset();
                } else {
                    line = gameplay->Observe(hud);
                    dialogue = line != nullptr;
                }
            }
            if (!line) {
                if (visible) {
                    ShowWindow(window, SW_HIDE);
                    std::cout << "Knight clear " << GetTickCount64() << std::endl;
                    visible = false;
                }
            } else if (!visible || line != displayed || !EqualRect(&client, &previous)) {
                if (dialogue && line != lastDialogue) {
                    if (lastDialogue) { panels.erase(lastDialogue); }
                    panels.emplace(line, RenderOverlay(*device.Get(), *line, style, width, height));
                    lastDialogue = line;
                }
                const CaptionFrame& frame = panels.at(line);
                if (!IsWindow(window)) { return; }
                if (GetForegroundWindow() != game) {
                    if (clock) { clock->Reset(); }
                    if (gameplay) { gameplay->Reset(); }
                    continue;
                }
                // With native subtitles enabled, USM text ends lower than ordinary dialogue.
                const LONG margin = !hud.empty() && !dialogue ? height / 24 : height / 12;
                POINT at{client.left + (width - static_cast<LONG>(frame.Width)) / 2,
                         client.bottom - margin - static_cast<LONG>(frame.Height)};
                Publish(window, at, frame);
                Require(SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0,
                    SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE | SWP_SHOWWINDOW), "Show Knight preview");
                displayed = line;
                if (dialogue) {
                    std::cout << "Knight HUD cue " << line->Text.size() << " rgb "
                              << std::hex << line->Speaker->Rgb << std::dec
                              << " at " << GetTickCount64() << " catalog="
                              << std::filesystem::path(line->CatalogKey()).string() << std::endl;
                } else if (clock) {
                    std::cout << "Knight movie cue " << line->Start.count() << " " << line->End.count()
                              << " at " << GetTickCount64() << std::endl;
                }
                std::cout << "Knight external panel " << width << "x" << height << " panel "
                          << frame.Width << "x" << frame.Height << " at " << at.x << "," << at.y << std::endl;
                previous = client;
                visible = true;
            }
        } else {
            if (clock) { clock->Reset(); }
            if (gameplay) { gameplay->Reset(); }
            if (visible) {
                ShowWindow(window, SW_HIDE);
                visible = false;
            }
            if (!game && GetTickCount64() >= deadline) {
                throw std::runtime_error("No foreground window matched the isolated Knight path within two minutes");
            }
        }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, clock ? 65 : 100, QS_ALLINPUT);
    }
}
