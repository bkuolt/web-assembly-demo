#include "helpers/GpuReadbackTestHelper.hpp"
#include "rhi/CommandList.hpp"
#include "rhi/Descriptors.hpp"
#include "rhi/Device.hpp"
#include <array>
#include <gtest/gtest.h>
#include <vector>

namespace {

constexpr uint32_t kWidth{64};
constexpr uint32_t kHeight{64};

constexpr const char* kTriangleWgsl = R"(
@vertex
fn vs_main(@builtin(vertex_index) vid: u32) -> @builtin(position) vec4<f32> {
    var pos = array<vec2<f32>, 3>(
        vec2<f32>(0.0, 0.75),
        vec2<f32>(-0.75, -0.75),
        vec2<f32>(0.75, -0.75)
    );
    return vec4<f32>(pos[vid], 0.0, 1.0);
}

@fragment
fn fs_main() -> @location(0) vec4<f32> {
    return vec4<f32>(1.0, 0.0, 0.0, 1.0);
}
)";

[[nodiscard]] bgl::core::Result<std::vector<uint8_t>> RenderGoldenTriangle(bgl::rhi::BackendType backend) {
    auto devRes{bgl::tests::CreateHeadlessTestDevice(backend, true)};
    if (!devRes) {
        return std::unexpected(devRes.error());
    }
    bgl::rhi::Device dev{std::move(*devRes)};

    auto texRes{dev.CreateTexture({
        .label = "GoldenTarget",
        .size = {kWidth, kHeight, 1},
        .format = bgl::rhi::Format::RGBA8Unorm,
        .usage = bgl::rhi::TextureUsage::RenderAttachment | bgl::rhi::TextureUsage::CopySrc,
    })};
    if (!texRes) {
        return std::unexpected(texRes.error());
    }
    auto viewRes{dev.CreateTextureView(texRes->Get())};
    if (!viewRes) {
        return std::unexpected(viewRes.error());
    }
    auto shaderRes{dev.CreateShader({.label = "GoldenTri", .wgsl = kTriangleWgsl, .validate = true})};
    if (!shaderRes) {
        return std::unexpected(shaderRes.error());
    }
    auto layoutRes{dev.CreatePipelineLayout({.label = "GoldenLayout"})};
    if (!layoutRes) {
        return std::unexpected(layoutRes.error());
    }
    const std::array<bgl::rhi::ColorTargetState, 1> targets{{{.format = bgl::rhi::Format::RGBA8Unorm}}};
    auto pipeRes{dev.CreateRenderPipeline({
        .label = "GoldenPipe",
        .layout = layoutRes->Get(),
        .vertexShader = shaderRes->Get(),
        .vertexEntry = "vs_main",
        .fragmentShader = shaderRes->Get(),
        .fragmentEntry = "fs_main",
        .colorTargets = targets,
    })};
    if (!pipeRes) {
        return std::unexpected(pipeRes.error());
    }

    bgl::rhi::CommandEncoder enc{"GoldenEnc"};
    const std::array<bgl::rhi::RenderPassColorAttachment, 1> colorAtt{{
        {.view = viewRes->Get(),
         .loadOp = bgl::rhi::LoadOp::Clear,
         .storeOp = bgl::rhi::StoreOp::Store,
         .clearValue = {0.0f, 0.0f, 1.0f, 1.0f}},
    }};
    {
        auto rp{enc.BeginRenderPass({.label = "GoldenPass", .colorAttachments = colorAtt})};
        rp.SetPipeline(pipeRes->Get());
        rp.Draw(3, 1, 0, 0);
    }
    dev.Submit(enc);
    dev.WaitIdle();

    return bgl::tests::ReadbackTextureRGBA8(dev, texRes->Get(), kWidth, kHeight);
}

TEST(GoldenImageTest, WebGpuGoldenTriangleReadback) {
    auto pixelsRes{RenderGoldenTriangle(bgl::rhi::BackendType::WebGpu)};
    ASSERT_TRUE(pixelsRes.has_value()) << pixelsRes.error();
    const auto& px{*pixelsRes};
    ASSERT_EQ(px.size(), kWidth * kHeight * 4u);

    // Corner (0, 0) must be clear blue (0, 0, 255, 255)
    EXPECT_EQ(px[0], 0);
    EXPECT_EQ(px[1], 0);
    EXPECT_EQ(px[2], 255);
    EXPECT_EQ(px[3], 255);

    // Center (32, 32) must be inside the red triangle (255, 0, 0, 255)
    const size_t centerOff{(32u * kWidth + 32u) * 4u};
    EXPECT_EQ(px[centerOff + 0], 255);
    EXPECT_EQ(px[centerOff + 1], 0);
    EXPECT_EQ(px[centerOff + 2], 0);
    EXPECT_EQ(px[centerOff + 3], 255);
}

TEST(GoldenImageTest, WebGpuVsVulkanRenderParity) {
    auto wgpuRes{RenderGoldenTriangle(bgl::rhi::BackendType::WebGpu)};
    ASSERT_TRUE(wgpuRes.has_value()) << wgpuRes.error();

    auto vkRes{RenderGoldenTriangle(bgl::rhi::BackendType::Vulkan)};
    if (!vkRes) {
        GTEST_SKIP() << "Vulkan backend unavailable in this environment: " << vkRes.error();
    }

    const auto metrics{bgl::tests::ComputeMaeAndPsnr(*wgpuRes, *vkRes)};
    EXPECT_LE(metrics.mae, 3.0);
    EXPECT_GE(metrics.psnrDb, 38.0);
}

} // namespace
