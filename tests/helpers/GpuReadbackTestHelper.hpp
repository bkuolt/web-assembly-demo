#ifndef BGL_TESTS_GPU_READBACK_TEST_HELPER_HPP
#define BGL_TESTS_GPU_READBACK_TEST_HELPER_HPP

#include "core/Types.hpp"
#include "rhi/CommandList.hpp"
#include "rhi/Descriptors.hpp"
#include "rhi/Device.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace bgl::tests {

[[nodiscard]] inline core::Result<rhi::Device> CreateHeadlessTestDevice(rhi::BackendType backend,
                                                                        bool enableValidation = true) {
    rhi::DeviceConfig cfg{};
    cfg.preferredBackend = backend;
    cfg.width = 64;
    cfg.height = 64;
    cfg.nativeWindowHandle = nullptr;
    cfg.enableValidation = enableValidation;
    return rhi::Device::Create(cfg);
}

[[nodiscard]] inline core::Result<std::vector<uint8_t>> ReadbackTextureRGBA8(rhi::Device& dev, rhi::TextureHandle tex,
                                                                             uint32_t width, uint32_t height) {
    const uint32_t unpaddedRowBytes{width * 4u};
    const uint32_t alignedRowBytes{(unpaddedRowBytes + 255u) & ~255u};
    const uint64_t totalBytes{static_cast<uint64_t>(alignedRowBytes) * height};

    auto readBufRes{dev.CreateBuffer({
        .label = "ReadbackStaging",
        .size = totalBytes,
        .usage = rhi::BufferUsage::CopyDst | rhi::BufferUsage::MapRead,
    })};
    if (!readBufRes) {
        return std::unexpected(readBufRes.error());
    }

    rhi::CommandEncoder enc{"ReadbackTex"};
    enc.CopyTextureToBuffer(
        {.texture = tex, .mipLevel = 0, .origin = {0, 0, 0}, .aspect = rhi::TextureAspect::All},
        {.buffer = readBufRes->Get(),
         .layout = {.offset = 0, .bytesPerRow = alignedRowBytes, .rowsPerImage = height}},
        {.width = width, .height = height, .depthOrArrayLayers = 1});
    dev.Submit(enc);
    dev.WaitIdle();

    std::vector<std::byte> raw(static_cast<size_t>(totalBytes));
    auto syncRes{dev.ReadBufferSync(readBufRes->Get(), 0, raw)};
    if (!syncRes) {
        return std::unexpected(syncRes.error());
    }

    std::vector<uint8_t> out(static_cast<size_t>(unpaddedRowBytes) * height);
    for (uint32_t y{0}; y < height; ++y) {
        const size_t srcOff{static_cast<size_t>(y) * alignedRowBytes};
        const size_t dstOff{static_cast<size_t>(y) * unpaddedRowBytes};
        std::memcpy(out.data() + dstOff, raw.data() + srcOff, unpaddedRowBytes);
    }
    return out;
}

struct ImageMetrics {
    double mae{0.0};
    double psnrDb{100.0};
};

[[nodiscard]] inline ImageMetrics ComputeMaeAndPsnr(std::span<const uint8_t> a, std::span<const uint8_t> b) noexcept {
    const size_t n{std::min(a.size(), b.size())};
    if (n == 0) {
        return {.mae = 255.0, .psnrDb = 0.0};
    }
    double sumAbs{0.0};
    double sumSq{0.0};
    for (size_t i{0}; i < n; ++i) {
        const double d{static_cast<double>(a[i]) - static_cast<double>(b[i])};
        sumAbs += std::abs(d);
        sumSq += d * d;
    }
    const double mae{sumAbs / static_cast<double>(n)};
    const double mse{sumSq / static_cast<double>(n)};
    const double psnr{(mse <= 1e-12) ? 100.0 : (10.0 * std::log10((255.0 * 255.0) / mse))};
    return {.mae = mae, .psnrDb = psnr};
}

} // namespace bgl::tests

#endif // BGL_TESTS_GPU_READBACK_TEST_HELPER_HPP
