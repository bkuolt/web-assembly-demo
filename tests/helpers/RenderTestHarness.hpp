#ifndef BGL_TESTS_RENDER_TEST_HARNESS_HPP
#define BGL_TESTS_RENDER_TEST_HARNESS_HPP

#include "GpuReadbackTestHelper.hpp"
#include "rhi/CommandList.hpp"
#include "rhi/Descriptors.hpp"
#include "rhi/Device.hpp"
#include <cstdint>
#include <gtest/gtest.h>
#include <vector>

namespace bgl::tests {

/**
 * @class RenderTestHarness
 * @brief Hermetic headless WebGPU offscreen test fixture with validation enabled by default.
 */
class RenderTestHarness {
public:
    explicit RenderTestHarness(uint32_t width = 64, uint32_t height = 64,
                               rhi::Format colorFormat = rhi::Format::RGBA8Unorm)
        : width_{width}, height_{height}, format_{colorFormat} {}

    [[nodiscard]] bool Initialize(rhi::BackendType backend = rhi::BackendType::WebGpu, bool enableValidation = true) {
        auto devRes{CreateHeadlessTestDevice(backend, enableValidation)};
        if (!devRes) {
            lastError_ = devRes.error();
            return false;
        }
        device_ = std::move(*devRes);

        auto texRes{device_.CreateTexture({
            .label = "HarnessColorTarget",
            .size = {width_, height_, 1},
            .format = format_,
            .usage = rhi::TextureUsage::RenderAttachment | rhi::TextureUsage::CopySrc,
        })};
        if (!texRes) {
            lastError_ = texRes.error();
            return false;
        }
        colorTex_ = std::move(*texRes);

        auto viewRes{device_.CreateTextureView(colorTex_.Get())};
        if (!viewRes) {
            lastError_ = viewRes.error();
            return false;
        }
        colorView_ = std::move(*viewRes);
        return true;
    }

    [[nodiscard]] rhi::Device& Device() noexcept { return device_; }
    [[nodiscard]] rhi::TextureHandle ColorTexture() const noexcept { return colorTex_.Get(); }
    [[nodiscard]] rhi::TextureViewHandle ColorView() const noexcept { return colorView_.Get(); }
    [[nodiscard]] const std::string& LastError() const noexcept { return lastError_; }

    [[nodiscard]] core::Result<std::vector<uint8_t>> SubmitAndReadbackRGBA8(rhi::CommandEncoder& enc) {
        device_.Submit(enc);
        device_.WaitIdle();
        return ReadbackTextureRGBA8(device_, colorTex_.Get(), width_, height_);
    }

private:
    uint32_t width_{64};
    uint32_t height_{64};
    rhi::Format format_{rhi::Format::RGBA8Unorm};
    rhi::Device device_{};
    rhi::UniqueTexture colorTex_{};
    rhi::UniqueTextureView colorView_{};
    std::string lastError_{};
};

} // namespace bgl::tests

#endif // BGL_TESTS_RENDER_TEST_HARNESS_HPP
