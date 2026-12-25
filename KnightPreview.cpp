#include "KnightOverlay.h"
#include <HelenHook/ArkhamCaptionStyle.h>
#include <HelenHook/CaptionCatalog.h>
#include <HelenHook/CaptionRenderer.h>
#include <HelenHook/D3d11CaptionPanel.h>
#include <wincodec.h>
#include <algorithm>
#include <cstring>
#include <cmath>
#include <iostream>
#include <optional>
#include <system_error>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "user32.lib")

namespace {
    using Microsoft::WRL::ComPtr;

    /** @brief Fail the smoke test on any lost resource, unavailable driver or invalid image. */
    void Check(HRESULT status, const char* operation) {
        if (FAILED(status)) { throw std::system_error(status, std::system_category(), operation); }
    }

    /** @brief Read one numeric HelenHook setting. All current choices fit a single decimal digit. */
    int Choice(const wchar_t* value, int low, int high) {
        if (value[0] < L'0' + low || value[0] > L'0' + high || value[1] != 0) {
            throw std::invalid_argument("Invalid caption option");
        }
        return value[0] - L'0';
    }

    /** @brief Use one known phrase. Legacy catalogs credit its voice preset without a character field. */
    helen::CaptionCue Sample(const wchar_t* file, int language) {
        const auto tracks = helen::CaptionCatalog::ReadTriggered(file, "batman-arkham-knight",
            "steam-13250859", language == 1 ? "pt-BR" : "en");
        const auto& lines = tracks.at(L"dialogue:Ace.upk#2498");
        if (lines.size() != 1 || lines[0].Start.count() != 0 ||
            (lines[0].Speaker && lines[0].Speaker->Name != L"Batman")) {
            throw std::runtime_error("Missing Knight sample identity");
        }
        auto line = lines[0];
        line.Speaker.reset();
        if (line.Kind == helen::CaptionKind::Thought) {
            line.Text.insert(0, language == 1 ? L"[Pensamento] " : L"[Thought] ");
        }
        line.Text.insert(0, language == 1 ? L"[PRÉVIA] " : L"[PREVIEW] ");
        return line;
    }

    /** @brief Encode the D3D11 back buffer readback directly, without CPU-side caption drawing. */
    void Save(const wchar_t* path, std::vector<UINT>& pixels, UINT width, UINT height) {
        if (std::filesystem::exists(path)) { throw std::runtime_error("Output already exists"); }
        ComPtr<IWICImagingFactory> factory;
        Check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&factory)), "WIC");
        ComPtr<IWICStream> stream;
        Check(factory->CreateStream(&stream), "PNG stream");
        Check(stream->InitializeFromFilename(path, GENERIC_WRITE), "PNG path");
        ComPtr<IWICBitmapEncoder> encoder;
        Check(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder), "PNG encoder");
        Check(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "PNG encoder init");
        ComPtr<IWICBitmapFrameEncode> frame;
        Check(encoder->CreateNewFrame(&frame, nullptr), "PNG frame");
        Check(frame->Initialize(nullptr), "PNG frame init");
        Check(frame->SetSize(width, height), "PNG dimensions");
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        Check(frame->SetPixelFormat(&format), "PNG format");
        if (format != GUID_WICPixelFormat32bppBGRA) { throw std::runtime_error("Expected BGRA encoder"); }
        Check(frame->WritePixels(height, width * 4, width * height * 4,
            reinterpret_cast<BYTE*>(pixels.data())), "PNG pixels");
        Check(frame->Commit(), "PNG commit");
        Check(encoder->Commit(), "PNG finalize");
    }

    /** @brief Copy the presented surface to packed rows while respecting driver pitch. */
    std::vector<UINT> Read(ID3D11Device& device, ID3D11DeviceContext& context, ID3D11Texture2D& back) {
        D3D11_TEXTURE2D_DESC desc{};
        back.GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = desc.MiscFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        Check(device.CreateTexture2D(&desc, nullptr, &staging), "Readback texture");
        context.CopyResource(staging.Get(), &back);
        std::vector<UINT> output(desc.Width * desc.Height);
        D3D11_MAPPED_SUBRESOURCE rows{};
        Check(context.Map(staging.Get(), 0, D3D11_MAP_READ, 0, &rows), "Readback map");
        for (UINT y = 0; y < desc.Height; ++y) {
            std::memcpy(output.data() + y * desc.Width, static_cast<BYTE*>(rows.pData) + y * rows.RowPitch,
                        desc.Width * sizeof(UINT));
        }
        context.Unmap(staging.Get(), 0);
        return output;
    }

    /** @brief Compare every output component to the expected premultiplied source-over blend, including margins. */
    void Verify(const std::vector<UINT>& pixels, const helen::CaptionFrame& frame, UINT width, UINT height) {
        const UINT left = (width - frame.Width) / 2;
        const UINT top = height - height / 12 - frame.Height;
        constexpr UINT background = 0xff304058;
        unsigned changed = 0;
        for (UINT y = 0; y < height; ++y) {
            for (UINT x = 0; x < width; ++x) {
                const UINT actual = pixels[y * width + x];
                if (x < left || y < top || x >= left + frame.Width || y >= top + frame.Height) {
                    if (actual != background) { throw std::runtime_error("Unexpected drawing outside panel"); }
                    continue;
                }
                const UINT src = frame.Pixels[(y - top) * frame.Width + x - left];
                const double inverse = 1.0 - (src >> 24) / 255.0;
                for (int shift = 0; shift <= 24; shift += 8) {
                    const double expected = ((src >> shift) & 255) + ((background >> shift) & 255) * inverse;
                    if (std::abs(expected - ((actual >> shift) & 255)) > 1.1) {
                        throw std::runtime_error("D3D11 blend or texel position mismatch");
                    }
                }
                if (actual != background) { ++changed; }
            }
        }
        if (changed < 100) { throw std::runtime_error("Empty Knight caption"); }
    }

    /** @brief Exercise a real DXGI swap chain on an isolated window and ensure it can resize after submission. */
    void Run(HWND window, const helen::CaptionCue& line, const helen::ArkhamCaptionStyle& style, const wchar_t* path) {
        constexpr UINT width = 1280;
        constexpr UINT height = 720;
        DXGI_SWAP_CHAIN_DESC desc{};
        desc.BufferDesc.Width = width;
        desc.BufferDesc.Height = height;
        desc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = desc.BufferCount = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.OutputWindow = window;
        desc.Windowed = TRUE;
        ComPtr<IDXGISwapChain> chain;
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        Check(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &desc,
            &chain, &device, nullptr, &context), "DXGI swap chain");
        helen::CaptionRenderer renderer(width * 4 / 5, height * 3 / 5);
        const auto frame = renderer.Render(std::span(&line, 1), line.Start, style.AtHeight(height));
        if (!frame) { throw std::runtime_error("Missing Knight frame"); }
        helen::D3d11CaptionPanel panel;
        panel.Initialize(*device.Get());
        panel.Upload(*frame);
        ComPtr<ID3D11Texture2D> back;
        Check(chain->GetBuffer(0, IID_PPV_ARGS(&back)), "GetBuffer");
        ComPtr<ID3D11RenderTargetView> target;
        Check(device->CreateRenderTargetView(back.Get(), nullptr, &target), "Background target");
        constexpr float color[]{48.f/255, 64.f/255, 88.f/255, 1.f};
        context->ClearRenderTargetView(target.Get(), color);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
        context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
        panel.Draw(*back.Get(), height / 12);
        D3D11_PRIMITIVE_TOPOLOGY restored{};
        context->IAGetPrimitiveTopology(&restored);
        ComPtr<ID3D11RenderTargetView> current;
        context->OMGetRenderTargets(1, &current, nullptr);
        if (restored != D3D11_PRIMITIVE_TOPOLOGY_LINELIST || current.Get() != target.Get()) {
            throw std::runtime_error("Caller state changed");
        }
        auto pixels = Read(*device.Get(), *context.Get(), *back.Get());
        Verify(pixels, *frame, width, height);
        Check(chain->Present(0, 0), "Present");
        panel.Clear();
        context->ClearRenderTargetView(target.Get(), color);
        panel.Draw(*back.Get(), height / 12);
        const auto blank = Read(*device.Get(), *context.Get(), *back.Get());
        if (std::any_of(blank.begin(), blank.end(), [](UINT value) { return value != 0xff304058; })) {
            throw std::runtime_error("A cleared caption drew stale pixels");
        }
        context->ClearState();
        current.Reset();
        target.Reset();
        back.Reset();
        Check(chain->ResizeBuffers(1, 960, 540, DXGI_FORMAT_UNKNOWN, 0), "ResizeBuffers");
        const auto overlay = helen::knight::RenderOverlay(*device.Get(), line, style, width, height);
        if (overlay.Pixels != frame->Pixels || overlay.Width != frame->Width || overlay.Height != frame->Height) {
            throw std::runtime_error("Standalone and external caption layouts differ");
        }
        Save(path, pixels, width, height);
        std::cout << "PASS Knight x64 D3D11 " << frame->Width << "x" << frame->Height
                  << " blend, bounds, host state, clear, resize, layered alpha and PNG\n";
    }
}

Microsoft::WRL::ComPtr<ID3D11Device> helen::knight::CreateOverlayDevice() {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    Check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context), "Overlay device");
    return device;
}

helen::CaptionFrame helen::knight::RenderOverlay(ID3D11Device& device, const CaptionCue& line, const ArkhamCaptionStyle& style,
                                               UINT width, UINT height) {
    CaptionRenderer renderer(width * 4 / 5, height * 3 / 5);
    auto frame = renderer.Render(std::span(&line, 1), line.Start, style.AtHeight(height));
    if (!frame) { throw std::runtime_error("Missing Knight preview frame"); }
    ComPtr<ID3D11DeviceContext> context;
    device.GetImmediateContext(&context);
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = frame->Width;
    desc.Height = frame->Height;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> target;
    Check(device.CreateTexture2D(&desc, nullptr, &target), "Overlay surface");
    ComPtr<ID3D11RenderTargetView> output;
    Check(device.CreateRenderTargetView(target.Get(), nullptr, &output), "Overlay view");
    constexpr float transparent[4]{};
    context->ClearRenderTargetView(output.Get(), transparent);
    D3d11CaptionPanel panel;
    panel.Initialize(device);
    panel.Upload(*frame);
    panel.Draw(*target.Get(), 0);
    auto pixels = Read(device, *context.Get(), *target.Get());
    if (pixels != frame->Pixels) { throw std::runtime_error("Overlay alpha readback mismatch"); }
    frame->Pixels = std::move(pixels);
    return std::move(*frame);
}

/** @brief Render a labeled test sample or follow the visible Knight movie using local catalog timing. */
int wmain(int argc, wchar_t** argv) {
    static_assert(sizeof(void*) == 8);
    const bool gameplay = argc == 11 && std::wstring_view(argv[7]) == L"--gameplay";
    const bool movies = gameplay || (argc == 10 && std::wstring_view(argv[7]) == L"--movies");
    const bool follow = movies || (argc == 9 && std::wstring_view(argv[7]) == L"--follow");
    if ((!follow && argc != 8) || (argc == 8 && std::wstring_view(argv[7]).starts_with(L"--"))) {
        std::cerr << "KnightPreview DB LANGUAGE SIZE BACKGROUND NAMES COLORS (OUTPUT.png | --follow BatmanAK.exe | --movies BatmanAK.exe INDEX | --gameplay BatmanAK.exe INDEX HUD)\n";
        return 2;
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) { return 2; }
    int result = 0;
    const DWORD flags = follow ? WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_LAYERED | WS_EX_TOOLWINDOW : 0;
    HWND window = CreateWindowExW(flags, L"STATIC", movies ? L"Knight movie captions" : L"Knight caption preview", WS_POPUP, 0, 0, 1280, 720,
        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    try {
        if (!window) { throw std::runtime_error("Missing preview window"); }
        const int language = Choice(argv[2], 1, 2);
        const helen::ArkhamCaptionStyle style(Choice(argv[3], 0, 5), Choice(argv[4], 0, 4),
            Choice(argv[5], 0, 1), Choice(argv[6], 0, 1));
        if (movies) {
            helen::knight::Source source(std::in_place_type<helen::knight::MovieClock>, argv[9],
                helen::CaptionCatalog::ReadTimed(argv[1], "batman-arkham-knight", "steam-13250859",
                                               language == 1 ? "pt-BR" : "en"));
            std::optional<helen::knight::HudMatcher> hud;
            if (gameplay) { hud.emplace(argv[1], argv[10], language == 1 ? "pt-BR" : "en"); }
            helen::knight::Follow(window, source, style, argv[8], hud ? &*hud : nullptr);
        } else if (follow) {
            helen::knight::Source source(Sample(argv[1], language));
            helen::knight::Follow(window, source, style, argv[8]);
        } else {
            Run(window, Sample(argv[1], language), style, argv[7]);
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    if (window && IsWindow(window)) { DestroyWindow(window); }
    CoUninitialize();
    return result;
}
