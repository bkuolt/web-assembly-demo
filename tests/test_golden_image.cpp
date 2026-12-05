#include "gpu/AabbRenderer.hpp"
#include "helpers/GpuReadbackTestHelper.hpp"
#include "helpers/RenderTestHarness.hpp"
#include "rhi/CommandList.hpp"
#include "rhi/Descriptors.hpp"
#include "rhi/Device.hpp"
#include <array>
#include <glm/gtc/matrix_transform.hpp>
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

// Precompiled SPIR-V for kTriangleWgsl (Naga adjustCoordinateSpace=true, validated with spirv-val vulkan1.3)
constexpr std::array<uint32_t, 228> kTriangleSpirv{{
    0x07230203u, 0x00010000u, 0x0000001cu, 0x0000002au, 0x00000000u, 0x00020011u, 0x00000001u, 0x0006000bu, 0x00000001u,
    0x4c534c47u, 0x6474732eu, 0x3035342eu, 0x00000000u, 0x0003000eu, 0x00000000u, 0x00000001u, 0x0007000fu, 0x00000000u,
    0x0000000fu, 0x6d5f7376u, 0x006e6961u, 0x0000000au, 0x0000000du, 0x0006000fu, 0x00000004u, 0x00000027u, 0x6d5f7366u,
    0x006e6961u, 0x00000026u, 0x00030010u, 0x00000027u, 0x00000007u, 0x00040047u, 0x00000007u, 0x00000006u, 0x00000008u,
    0x00040047u, 0x0000000au, 0x0000000bu, 0x0000002au, 0x00040047u, 0x0000000du, 0x0000000bu, 0x00000000u, 0x00040047u,
    0x00000026u, 0x0000001eu, 0x00000000u, 0x00020013u, 0x00000002u, 0x00040015u, 0x00000003u, 0x00000020u, 0x00000000u,
    0x00030016u, 0x00000005u, 0x00000020u, 0x00040017u, 0x00000004u, 0x00000005u, 0x00000004u, 0x00040017u, 0x00000006u,
    0x00000005u, 0x00000002u, 0x0004002bu, 0x00000003u, 0x00000008u, 0x00000003u, 0x0004001cu, 0x00000007u, 0x00000006u,
    0x00000008u, 0x00040020u, 0x0000000bu, 0x00000001u, 0x00000003u, 0x0004003bu, 0x0000000bu, 0x0000000au, 0x00000001u,
    0x00040020u, 0x0000000eu, 0x00000003u, 0x00000004u, 0x0004003bu, 0x0000000eu, 0x0000000du, 0x00000003u, 0x00030021u,
    0x00000010u, 0x00000002u, 0x0004002bu, 0x00000005u, 0x00000011u, 0x00000000u, 0x0004002bu, 0x00000005u, 0x00000012u,
    0x3f400000u, 0x0005002cu, 0x00000006u, 0x00000013u, 0x00000011u, 0x00000012u, 0x0004002bu, 0x00000005u, 0x00000014u,
    0xbf400000u, 0x0005002cu, 0x00000006u, 0x00000015u, 0x00000014u, 0x00000014u, 0x0005002cu, 0x00000006u, 0x00000016u,
    0x00000012u, 0x00000014u, 0x0006002cu, 0x00000007u, 0x00000017u, 0x00000013u, 0x00000015u, 0x00000016u, 0x0004002bu,
    0x00000005u, 0x00000018u, 0x3f800000u, 0x00040020u, 0x0000001au, 0x00000007u, 0x00000007u, 0x00040020u, 0x0000001cu,
    0x00000007u, 0x00000006u, 0x00040020u, 0x00000020u, 0x00000003u, 0x00000005u, 0x0004002bu, 0x00000003u, 0x00000021u,
    0x00000001u, 0x0004003bu, 0x0000000eu, 0x00000026u, 0x00000003u, 0x0007002cu, 0x00000004u, 0x00000028u, 0x00000018u,
    0x00000011u, 0x00000011u, 0x00000018u, 0x00050036u, 0x00000002u, 0x0000000fu, 0x00000000u, 0x00000010u, 0x000200f8u,
    0x00000009u, 0x0005003bu, 0x0000001au, 0x00000019u, 0x00000007u, 0x00000017u, 0x0004003du, 0x00000003u, 0x0000000cu,
    0x0000000au, 0x000200f9u, 0x0000001bu, 0x000200f8u, 0x0000001bu, 0x00050041u, 0x0000001cu, 0x0000001du, 0x00000019u,
    0x0000000cu, 0x0004003du, 0x00000006u, 0x0000001eu, 0x0000001du, 0x00060050u, 0x00000004u, 0x0000001fu, 0x0000001eu,
    0x00000011u, 0x00000018u, 0x0003003eu, 0x0000000du, 0x0000001fu, 0x00050041u, 0x00000020u, 0x00000022u, 0x0000000du,
    0x00000021u, 0x0004003du, 0x00000005u, 0x00000023u, 0x00000022u, 0x0004007fu, 0x00000005u, 0x00000024u, 0x00000023u,
    0x0003003eu, 0x00000022u, 0x00000024u, 0x000100fdu, 0x00010038u, 0x00050036u, 0x00000002u, 0x00000027u, 0x00000000u,
    0x00000010u, 0x000200f8u, 0x00000025u, 0x000200f9u, 0x00000029u, 0x000200f8u, 0x00000029u, 0x0003003eu, 0x00000026u,
    0x00000028u, 0x000100fdu, 0x00010038u,
}};

[[nodiscard]] bgl::core::Result<std::vector<uint8_t>> RenderGoldenTriangle(bgl::rhi::BackendType backend) {
    bgl::tests::RenderTestHarness harness{kWidth, kHeight, bgl::rhi::Format::RGBA8Unorm};
    if (!harness.Initialize(backend, true)) {
        return std::unexpected(harness.LastError());
    }
    bgl::rhi::Device& dev{harness.Device()};

    auto shaderRes{dev.CreateShader({
        .label = "GoldenTri",
        .wgsl = kTriangleWgsl,
        .spirv = kTriangleSpirv,
        .validate = true,
    })};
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
        {.view = harness.ColorView(),
         .loadOp = bgl::rhi::LoadOp::Clear,
         .storeOp = bgl::rhi::StoreOp::Store,
         .clearValue = {0.0f, 0.0f, 1.0f, 1.0f}},
    }};
    {
        auto rp{enc.BeginRenderPass({.label = "GoldenPass", .colorAttachments = colorAtt})};
        rp.SetPipeline(pipeRes->Get());
        rp.Draw(3, 1, 0, 0);
    }
    return harness.SubmitAndReadbackRGBA8(enc);
}

void VerifyAabbMultiFlushIsolation(bgl::rhi::BackendType backend) {
    bgl::tests::RenderTestHarness harness{kWidth, kHeight, bgl::rhi::Format::RGBA8Unorm};
    if (!harness.Initialize(backend, true)) {
        GTEST_SKIP() << "Backend unavailable: " << harness.LastError();
    }
    bgl::rhi::Device& dev{harness.Device()};

    auto depthTexRes{dev.CreateTexture({
        .label = "AabbTestDepth",
        .size = {kWidth, kHeight, 1},
        .format = bgl::rhi::Format::Depth24Plus,
        .usage = bgl::rhi::TextureUsage::RenderAttachment,
    })};
    ASSERT_TRUE(depthTexRes.has_value()) << depthTexRes.error();
    auto depthViewRes{dev.CreateTextureView(depthTexRes->Get())};
    ASSERT_TRUE(depthViewRes.has_value()) << depthViewRes.error();

    bgl::gpu::AabbRenderer aabb;
    auto initRes{aabb.Initialize(&dev, bgl::rhi::Format::RGBA8Unorm, 1, bgl::rhi::Format::Depth24Plus)};
    ASSERT_TRUE(initRes.has_value()) << initRes.error();
    aabb.ResetFrameOffset();

    const bgl::core::AABB box{glm::vec3{-0.2f, -0.5f, 0.2f}, glm::vec3{0.2f, 0.5f, 0.8f}};
    const glm::mat4 leftVp{glm::translate(glm::mat4{1.0f}, glm::vec3{-0.55f, 0.0f, 0.0f})};
    const glm::mat4 rightVp{glm::translate(glm::mat4{1.0f}, glm::vec3{0.55f, 0.0f, 0.0f})};

    bgl::rhi::CommandEncoder enc{"AabbMultiFlushEnc"};
    const std::array<bgl::rhi::RenderPassColorAttachment, 1> colorAtt{{
        {.view = harness.ColorView(),
         .loadOp = bgl::rhi::LoadOp::Clear,
         .storeOp = bgl::rhi::StoreOp::Store,
         .clearValue = {0.0f, 0.0f, 0.0f, 1.0f}},
    }};
    {
        auto pass{enc.BeginRenderPass({
            .label = "AabbMultiFlushPass",
            .colorAttachments = colorAtt,
            .depthAttachment =
                bgl::rhi::RenderPassDepthAttachment{
                    .view = depthViewRes->Get(),
                    .depthLoadOp = bgl::rhi::LoadOp::Clear,
                    .depthStoreOp = bgl::rhi::StoreOp::Store,
                    .depthClearValue = 1.0f,
                },
        })};
        aabb.RenderAABB(pass, box, leftVp, glm::vec4{1.0f, 0.0f, 0.0f, 1.0f});
        aabb.RenderAABB(pass, box, rightVp, glm::vec4{0.0f, 1.0f, 0.0f, 1.0f});
    }

    auto readRes{harness.SubmitAndReadbackRGBA8(enc)};
    ASSERT_TRUE(readRes.has_value()) << readRes.error();
    const auto& px{*readRes};

    uint32_t leftRedCount{0};
    uint32_t rightGreenCount{0};
    for (uint32_t y{0}; y < kHeight; ++y) {
        for (uint32_t x{0}; x < kWidth; ++x) {
            const size_t off{(static_cast<size_t>(y) * kWidth + x) * 4u};
            if (x < kWidth / 2u && px[off + 0] > 180 && px[off + 1] == 0) {
                ++leftRedCount;
            }
            if (x >= kWidth / 2u && px[off + 1] > 180 && px[off + 0] == 0) {
                ++rightGreenCount;
            }
        }
    }
    EXPECT_GT(leftRedCount, 0u) << "First flush viewProj at dynamic slot 0 must not be overwritten by second flush";
    EXPECT_GT(rightGreenCount, 0u) << "Second flush viewProj at dynamic slot 1 must render on the right half";
    aabb.Shutdown();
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

TEST(GoldenImageTest, WebGpuAabbMultiFlushDynamicUniformIsolation) {
    VerifyAabbMultiFlushIsolation(bgl::rhi::BackendType::WebGpu);
}

TEST(GoldenImageTest, VulkanAabbMultiFlushDynamicUniformIsolation) {
    VerifyAabbMultiFlushIsolation(bgl::rhi::BackendType::Vulkan);
}

} // namespace
