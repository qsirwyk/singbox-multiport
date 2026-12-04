#include "country_flags.h"

#include <d3d11.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <vector>

namespace country_flags {
namespace {

constexpr std::string_view kCodes =
#include "country_flag_codes.inc"
    ;
constexpr int kColumns = 16;
constexpr int kFlagWidth = 40;
constexpr int kFlagHeight = 30;
constexpr int kTileWidth = kFlagWidth + 2;
constexpr int kTileHeight = kFlagHeight + 2;
constexpr UINT kWidth = kColumns * kTileWidth;
constexpr UINT kHeight = ((kCodes.size() / 2 + kColumns - 1) / kColumns) * kTileHeight;

using Microsoft::WRL::ComPtr;
ComPtr<ID3D11ShaderResourceView> atlas;

void loadAtlas(ID3D11Device* device, BYTE* data, DWORD size) {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(factory.GetAddressOf()))) ||
        FAILED(factory->CreateStream(stream.GetAddressOf())) ||
        FAILED(stream->InitializeFromMemory(data, size)) ||
        FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr,
                                                WICDecodeMetadataCacheOnDemand,
                                                decoder.GetAddressOf())) ||
        FAILED(decoder->GetFrame(0, frame.GetAddressOf())) ||
        FAILED(factory->CreateFormatConverter(converter.GetAddressOf())) ||
        FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA,
                                     WICBitmapDitherTypeNone, nullptr, 0.0,
                                     WICBitmapPaletteTypeCustom)))
        return;

    UINT width = 0, height = 0;
    if (FAILED(converter->GetSize(&width, &height)) || width != kWidth || height != kHeight)
        return;
    const UINT pitch = width * 4;
    std::vector<BYTE> pixels(pitch * height);
    if (FAILED(converter->CopyPixels(nullptr, pitch, pitch * height, pixels.data()))) return;

    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA initial = {pixels.data(), pitch, 0};
    ComPtr<ID3D11Texture2D> image;
    if (SUCCEEDED(device->CreateTexture2D(&desc, &initial, image.GetAddressOf())))
        device->CreateShaderResourceView(image.Get(), nullptr, atlas.GetAddressOf());
}

}  // namespace

void load(ID3D11Device* device) {
    if (atlas || !device) return;
    const HMODULE module = GetModuleHandleW(nullptr);
    const HRSRC resource = FindResourceW(module, L"COUNTRY_FLAGS", RT_RCDATA);
    if (!resource) return;
    const HGLOBAL loaded = LoadResource(module, resource);
    auto* data = loaded ? static_cast<BYTE*>(LockResource(loaded)) : nullptr;
    if (!data) return;

    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(com) || com == RPC_E_CHANGED_MODE)
        loadAtlas(device, data, SizeofResource(module, resource));
    if (SUCCEEDED(com)) CoUninitialize();
}

void release() { atlas.Reset(); }

bool find(std::string_view country, ImTextureID& texture, ImVec2& uvMin, ImVec2& uvMax) {
    if (!atlas || country.size() != 2) return false;
    std::size_t i = 0;
    while (i < kCodes.size() &&
           (kCodes[i] != country[0] - 'A' + 'a' || kCodes[i + 1] != country[1] - 'A' + 'a'))
        i += 2;
    if (i == kCodes.size()) return false;

    const int index = static_cast<int>(i / 2);
    const float x = static_cast<float>(index % kColumns * kTileWidth + 1);
    const float y = static_cast<float>(index / kColumns * kTileHeight + 1);
    uvMin = ImVec2((x + 0.5f) / kWidth, (y + 0.5f) / kHeight);
    uvMax = ImVec2((x + kFlagWidth - 0.5f) / kWidth, (y + kFlagHeight - 0.5f) / kHeight);
    texture = reinterpret_cast<ImTextureID>(atlas.Get());
    return true;
}

}  // namespace country_flags
