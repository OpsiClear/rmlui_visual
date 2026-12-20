#include <rmlui_visual/image_decode.hpp>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincodec.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

namespace rmlui_visual {
namespace {

template <typename T>
T read_unaligned(const std::uint8_t* ptr) {
    T out{};
    std::memcpy(&out, ptr, sizeof(T));
    return out;
}

#ifdef _WIN32
template <typename T>
struct ComPtr {
    T* ptr = nullptr;
    ComPtr() = default;
    ~ComPtr() { reset(); }
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;
    void reset() {
        if (ptr) {
            ptr->Release();
            ptr = nullptr;
        }
    }
    T** put() {
        reset();
        return &ptr;
    }
    T* operator->() const { return ptr; }
    explicit operator bool() const { return ptr != nullptr; }
};
#endif

} // namespace

DecodedImage decode_image_rgba8(const Blob& blob) {
    DecodedImage img;
    if (blob.empty()) return img;

    static constexpr std::uint64_t max_image_pixels = 16u * 1024u * 1024u;
    // Fast path for raw typed image tensors [H, W, 3|4] or [H, W].
    if ((blob.shape.size() == 3 && (blob.shape[2] == 3 || blob.shape[2] == 4)) || blob.shape.size() == 2) {
        const std::uint64_t h = blob.shape[0];
        const std::uint64_t w = blob.shape[1];
        const std::uint64_t c = blob.shape.size() == 3 ? blob.shape[2] : 1;
        if (h > 0 && w > 0 && h <= 8192 && w <= 8192 && w * h <= max_image_pixels) {
            const std::size_t pixels = static_cast<std::size_t>(w * h);
            if (blob.dtype == BlobDType::UInt8 && blob.byte_size() >= pixels * static_cast<std::size_t>(c)) {
                img.width = static_cast<std::uint32_t>(w);
                img.height = static_cast<std::uint32_t>(h);
                img.rgba.resize(pixels * 4, 255);
                const auto* src = blob.bytes();
                for (std::size_t i = 0; i < pixels; ++i) {
                    if (c == 1) {
                        img.rgba[i * 4] = img.rgba[i * 4 + 1] = img.rgba[i * 4 + 2] = src[i];
                    } else {
                        img.rgba[i * 4] = src[i * c];
                        img.rgba[i * 4 + 1] = src[i * c + 1];
                        img.rgba[i * 4 + 2] = src[i * c + 2];
                        if (c == 4) img.rgba[i * 4 + 3] = src[i * c + 3];
                    }
                }
                return img;
            }
            if (blob.dtype == BlobDType::Float32 && blob.byte_size() >= pixels * static_cast<std::size_t>(c) * 4) {
                img.width = static_cast<std::uint32_t>(w);
                img.height = static_cast<std::uint32_t>(h);
                img.rgba.resize(pixels * 4, 255);
                const auto to_byte = [](float v) -> std::uint8_t {
                    if (!std::isfinite(v)) return 0;
                    const float clamped = std::max(0.f, std::min(1.f, v));
                    return static_cast<std::uint8_t>(std::lround(clamped * 255.f));
                };
                const auto* src = blob.bytes();
                for (std::size_t i = 0; i < pixels; ++i) {
                    const std::size_t base = i * static_cast<std::size_t>(c) * 4;
                    if (c == 1) {
                        const auto v = to_byte(read_unaligned<float>(src + base));
                        img.rgba[i * 4] = img.rgba[i * 4 + 1] = img.rgba[i * 4 + 2] = v;
                    } else {
                        img.rgba[i * 4] = to_byte(read_unaligned<float>(src + base));
                        img.rgba[i * 4 + 1] = to_byte(read_unaligned<float>(src + base + 4));
                        img.rgba[i * 4 + 2] = to_byte(read_unaligned<float>(src + base + 8));
                        if (c == 4) img.rgba[i * 4 + 3] = to_byte(read_unaligned<float>(src + base + 12));
                    }
                }
                return img;
            }
        }
    }

    // Cross-platform PNG and baseline JPEG decoding.
    if (blob.byte_size() >= 8) {
        const auto* raw = blob.bytes();
        if (raw[0] == 0x89 && raw[1] == 0x50 && raw[2] == 0x4E && raw[3] == 0x47) {
            img = decode_png_rgba8(raw, blob.byte_size());
            if (!img.rgba.empty()) return img;
            img = {};
        }
        if (raw[0] == 0xFF && raw[1] == 0xD8) {
            img = decode_jpeg_rgba8(raw, blob.byte_size());
            if (!img.rgba.empty()) return img;
            img = {};
        }
    }

#ifdef _WIN32
    const HRESULT com_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool owns_com = (com_hr == S_OK || com_hr == S_FALSE);
    if (FAILED(com_hr) && com_hr != RPC_E_CHANGED_MODE) return img;

    {
        ComPtr<IWICImagingFactory> factory;
        if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                IID_PPV_ARGS(factory.put())))) {
            ComPtr<IWICStream> stream;
            if (blob.byte_size() <= static_cast<std::size_t>(std::numeric_limits<DWORD>::max()) &&
                    SUCCEEDED(factory->CreateStream(stream.put()))) {
                const auto stream_hr = stream->InitializeFromMemory(
                    const_cast<BYTE*>(reinterpret_cast<const BYTE*>(blob.bytes())),
                    static_cast<DWORD>(blob.byte_size()));
                ComPtr<IWICBitmapDecoder> decoder;
                if (SUCCEEDED(stream_hr) && SUCCEEDED(factory->CreateDecoderFromStream(
                        stream.ptr, nullptr, WICDecodeMetadataCacheOnDemand, decoder.put()))) {
                    ComPtr<IWICBitmapFrameDecode> frame;
                    if (SUCCEEDED(decoder->GetFrame(0, frame.put()))) {
                        UINT w = 0, h = 0;
                        if (SUCCEEDED(frame->GetSize(&w, &h)) && w > 0 && h > 0 && w <= 8192 && h <= 8192 &&
                                static_cast<std::uint64_t>(w) * h <= max_image_pixels) {
                            ComPtr<IWICFormatConverter> converter;
                            if (SUCCEEDED(factory->CreateFormatConverter(converter.put())) &&
                                    SUCCEEDED(converter->Initialize(frame.ptr, GUID_WICPixelFormat32bppRGBA,
                                        WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                                std::vector<std::uint8_t> pixels(static_cast<std::size_t>(w) * h * 4);
                                if (SUCCEEDED(converter->CopyPixels(nullptr, w * 4,
                                        static_cast<UINT>(pixels.size()), pixels.data()))) {
                                    img.width = w;
                                    img.height = h;
                                    img.rgba = std::move(pixels);
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    if (owns_com) CoUninitialize();
#endif
    return img;
}

} // namespace rmlui_visual
