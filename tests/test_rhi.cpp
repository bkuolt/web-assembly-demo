/**
 * @file test_rhi.cpp
 * @brief Unit tests for `bgl::rhi` C++23 generational handles, SlotPool ABA safety, PMR CommandEncoder,
 *        runtime backend switching (`Auto`, `Vulkan`, `WebGpu`), and cross-backend compute/render parity.
 */
#include "rhi/CommandList.hpp"
#include "rhi/Descriptors.hpp"
#include "rhi/Device.hpp"
#include "rhi/Handles.hpp"
#include "rhi/SlotPool.hpp"
#include "rhi/Types.hpp"
#include <array>
#include <cstdint>
#include <cstdlib>
#include "helpers/RenderTestHarness.hpp"
#include <cstring>
#include <gtest/gtest.h>
#include <span>
#include <vector>

using namespace bgl;

namespace {

constexpr std::string_view kDoubleShaderWgsl{R"(
    @group(0) @binding(0) var<storage, read_write> data : array<u32>;
    @compute @workgroup_size(4)
    fn cs_main(@builtin(global_invocation_id) gid : vec3<u32>) {
        if (gid.x < 4u) {
            data[gid.x] = data[gid.x] * 2u + 1u;
        }
    }
)"};

constexpr std::array<uint32_t, 208> kDoubleShaderSpirv{{
    0x07230203u, 0x00010000u, 0x0000001cu, 0x00000024u, 0x00000000u, 0x00020011u, 0x00000001u, 0x000b000au, 0x5f565053u,
    0x5f52484bu, 0x726f7473u, 0x5f656761u, 0x66667562u, 0x735f7265u, 0x61726f74u, 0x635f6567u, 0x7373616cu, 0x00000000u,
    0x0006000bu, 0x00000001u, 0x4c534c47u, 0x6474732eu, 0x3035342eu, 0x00000000u, 0x0003000eu, 0x00000000u, 0x00000001u,
    0x0006000fu, 0x00000005u, 0x0000000du, 0x6d5f7363u, 0x006e6961u, 0x0000000au, 0x00060010u, 0x0000000du, 0x00000011u,
    0x00000004u, 0x00000001u, 0x00000001u, 0x00040047u, 0x00000004u, 0x00000006u, 0x00000004u, 0x00040047u, 0x00000006u,
    0x00000022u, 0x00000000u, 0x00040047u, 0x00000006u, 0x00000021u, 0x00000000u, 0x00030047u, 0x00000007u, 0x00000002u,
    0x00050048u, 0x00000007u, 0x00000000u, 0x00000023u, 0x00000000u, 0x00040047u, 0x0000000au, 0x0000000bu, 0x0000001cu,
    0x00020013u, 0x00000002u, 0x00040015u, 0x00000003u, 0x00000020u, 0x00000000u, 0x0003001du, 0x00000004u, 0x00000003u,
    0x00040017u, 0x00000005u, 0x00000003u, 0x00000003u, 0x0003001eu, 0x00000007u, 0x00000004u, 0x00040020u, 0x00000008u,
    0x0000000cu, 0x00000007u, 0x0004003bu, 0x00000008u, 0x00000006u, 0x0000000cu, 0x00040020u, 0x0000000bu, 0x00000001u,
    0x00000005u, 0x0004003bu, 0x0000000bu, 0x0000000au, 0x00000001u, 0x00030021u, 0x0000000eu, 0x00000002u, 0x00040020u,
    0x0000000fu, 0x0000000cu, 0x00000004u, 0x0004002bu, 0x00000003u, 0x00000010u, 0x00000000u, 0x0004002bu, 0x00000003u,
    0x00000012u, 0x00000004u, 0x0004002bu, 0x00000003u, 0x00000013u, 0x00000002u, 0x0004002bu, 0x00000003u, 0x00000014u,
    0x00000001u, 0x00020014u, 0x00000017u, 0x00040020u, 0x0000001du, 0x0000000cu, 0x00000003u, 0x00050036u, 0x00000002u,
    0x0000000du, 0x00000000u, 0x0000000eu, 0x000200f8u, 0x00000009u, 0x0004003du, 0x00000005u, 0x0000000cu, 0x0000000au,
    0x00050041u, 0x0000000fu, 0x00000011u, 0x00000006u, 0x00000010u, 0x000200f9u, 0x00000015u, 0x000200f8u, 0x00000015u,
    0x00050051u, 0x00000003u, 0x00000016u, 0x0000000cu, 0x00000000u, 0x000500b0u, 0x00000017u, 0x00000018u, 0x00000016u,
    0x00000012u, 0x000300f7u, 0x00000019u, 0x00000000u, 0x000400fau, 0x00000018u, 0x0000001au, 0x0000001bu, 0x000200f8u,
    0x0000001au, 0x00050051u, 0x00000003u, 0x0000001cu, 0x0000000cu, 0x00000000u, 0x00050051u, 0x00000003u, 0x0000001eu,
    0x0000000cu, 0x00000000u, 0x00050041u, 0x0000001du, 0x0000001fu, 0x00000011u, 0x0000001eu, 0x0004003du, 0x00000003u,
    0x00000020u, 0x0000001fu, 0x00050084u, 0x00000003u, 0x00000021u, 0x00000020u, 0x00000013u, 0x00050080u, 0x00000003u,
    0x00000022u, 0x00000021u, 0x00000014u, 0x00050041u, 0x0000001du, 0x00000023u, 0x00000011u, 0x0000001cu, 0x0003003eu,
    0x00000023u, 0x00000022u, 0x000100fdu, 0x000200f8u, 0x0000001bu, 0x000100fdu, 0x000200f8u, 0x00000019u, 0x000100fdu,
    0x00010038u,
}};

void RunComputeAndClearParityOnBackend(rhi::BackendType requestedBackend) {
    auto devRes{rhi::Device::Create({
        .preferredBackend = requestedBackend,
        .width = 64,
        .height = 64,
        .nativeWindowHandle = nullptr,
    })};
    if (!devRes) {
        GTEST_SKIP() << "Headless RHI adapter unavailable for backend " << core::GetBackendTypeName(requestedBackend)
                     << ": " << devRes.error();
    }
    rhi::Device device{std::move(*devRes)};
    if (requestedBackend != rhi::BackendType::Auto) {
        EXPECT_EQ(device.GetBackendType(), requestedBackend);
    }
    EXPECT_FALSE(device.GetAdapterName().empty());

    const std::array<uint32_t, 4> inputValues{10u, 20u, 30u, 40u};
    auto storageBufRes{device.CreateBuffer({
        .label = "StorageBuf",
        .usage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopySrc,
        .initialData = std::as_bytes(std::span{inputValues}),
    })};
    ASSERT_TRUE(storageBufRes.has_value()) << storageBufRes.error();

    auto readbackBufRes{device.CreateBuffer({
        .label = "ReadbackBuf",
        .size = sizeof(inputValues),
        .usage = rhi::BufferUsage::MapRead | rhi::BufferUsage::CopyDst,
    })};
    ASSERT_TRUE(readbackBufRes.has_value()) << readbackBufRes.error();

    auto shaderRes{device.CreateShader({
        .label = "DoubleCompute",
        .wgsl = kDoubleShaderWgsl,
        .spirv = kDoubleShaderSpirv,
        .validate = true,
    })};
    ASSERT_TRUE(shaderRes.has_value()) << shaderRes.error();

    const std::array<rhi::BindGroupLayoutEntry, 1> bglEntries{{
        rhi::BindGroupLayoutEntry::StorageBuffer(0, rhi::ShaderStage::Compute, /*readOnly=*/false),
    }};
    auto bglRes{device.CreateBindGroupLayout({.label = "DoubleBGL", .entries = bglEntries})};
    ASSERT_TRUE(bglRes.has_value());

    const std::array<rhi::BindGroupLayoutHandle, 1> layouts{{bglRes->Get()}};
    auto plRes{device.CreatePipelineLayout({.label = "DoublePL", .bindGroupLayouts = layouts})};
    ASSERT_TRUE(plRes.has_value());

    auto cpRes{device.CreateComputePipeline({
        .label = "DoubleCP",
        .layout = *plRes,
        .shader = *shaderRes,
        .entryPoint = "cs_main",
    })};
    ASSERT_TRUE(cpRes.has_value());

    const std::array<rhi::BindGroupEntry, 1> bgEntries{{
        rhi::BindGroupEntry::Buffer(0, *storageBufRes),
    }};
    auto bgRes{device.CreateBindGroup({.label = "DoubleBG", .layout = *bglRes, .entries = bgEntries})};
    ASSERT_TRUE(bgRes.has_value());

    // Also test offscreen render pass clear + texture-to-buffer copy readback
    auto colorTexRes{device.CreateTexture({
        .label = "ClearColorTex",
        .size = {64, 1, 1},
        .mipLevelCount = 1,
        .sampleCount = 1,
        .dimension = rhi::TextureDimension::Tex2D,
        .format = rhi::Format::RGBA8Unorm,
        .usage = rhi::TextureUsage::RenderAttachment | rhi::TextureUsage::CopySrc,
    })};
    ASSERT_TRUE(colorTexRes.has_value()) << colorTexRes.error();
    auto colorViewRes{device.CreateTextureView(*colorTexRes, {.label = "ClearColorView"})};
    ASSERT_TRUE(colorViewRes.has_value()) << colorViewRes.error();

    auto texReadbackRes{device.CreateBuffer({
        .label = "TexReadbackBuf",
        .size = 256u,
        .usage = rhi::BufferUsage::MapRead | rhi::BufferUsage::CopyDst,
    })};
    ASSERT_TRUE(texReadbackRes.has_value()) << texReadbackRes.error();

    rhi::CommandEncoder encoder{"ComputeAndRenderParityEncoder"};
    {
        auto cpass{encoder.BeginComputePass({.label = "DoublePass"})};
        cpass.SetPipeline(*cpRes);
        cpass.SetBindGroup(0, *bgRes);
        cpass.Dispatch(1);
    }
    encoder.CopyBufferToBuffer(*storageBufRes, 0, *readbackBufRes, 0, sizeof(inputValues));

    {
        const std::array<rhi::RenderPassColorAttachment, 1> colorAtts{{
            {
                .view = *colorViewRes,
                .loadOp = rhi::LoadOp::Clear,
                .storeOp = rhi::StoreOp::Store,
                .clearValue = {1.0, 0.0, 0.0, 1.0},
            },
        }};
        auto rpass{encoder.BeginRenderPass({.label = "ClearRedPass", .colorAttachments = colorAtts})};
        rpass.End();
    }
    encoder.CopyTextureToBuffer(
        {.texture = *colorTexRes, .mipLevel = 0, .origin = {0, 0, 0}},
        {.buffer = *texReadbackRes, .layout = {.offset = 0, .bytesPerRow = 256u, .rowsPerImage = 1u}}, {64u, 1u, 1u});

    device.Submit(encoder);

    std::array<uint32_t, 4> outputValues{};
    auto readRes{device.ReadBufferSync(*readbackBufRes, 0, std::as_writable_bytes(std::span{outputValues}))};
    ASSERT_TRUE(readRes.has_value()) << readRes.error();
    EXPECT_EQ(outputValues[0], 21u);
    EXPECT_EQ(outputValues[1], 41u);
    EXPECT_EQ(outputValues[2], 61u);
    EXPECT_EQ(outputValues[3], 81u);

    std::array<uint8_t, 4> pixel0{};
    auto pxReadRes{device.ReadBufferSync(*texReadbackRes, 0, std::as_writable_bytes(std::span{pixel0}))};
    ASSERT_TRUE(pxReadRes.has_value()) << pxReadRes.error();
    EXPECT_EQ(pixel0[0], 255u);
    EXPECT_EQ(pixel0[1], 0u);
    EXPECT_EQ(pixel0[2], 0u);
    EXPECT_EQ(pixel0[3], 255u);

    // Verify Unique<H> out-of-order destruction safety when Device is shut down before handles go out of scope
    device.Shutdown();
}

void RunMultiPipelineBindGroupSwitchParityOnBackend(rhi::BackendType requestedBackend) {
    auto devRes{rhi::Device::Create({
        .preferredBackend = requestedBackend,
        .width = 64,
        .height = 64,
        .nativeWindowHandle = nullptr,
        .enableValidation = true,
    })};
    if (!devRes) {
        GTEST_SKIP() << "Headless RHI adapter unavailable for backend " << core::GetBackendTypeName(requestedBackend)
                     << ": " << devRes.error();
    }
    rhi::Device device{std::move(*devRes)};

    const std::array<uint32_t, 4> inputValues{10u, 20u, 30u, 40u};
    auto storageBufRes{device.CreateBuffer({
        .label = "SwitchStorageBuf",
        .usage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopySrc,
        .initialData = std::as_bytes(std::span{inputValues}),
    })};
    ASSERT_TRUE(storageBufRes.has_value()) << storageBufRes.error();

    const std::array<uint32_t, 4> dummyUbo{1u, 2u, 3u, 4u};
    auto uniformBufRes{device.CreateBuffer({
        .label = "SwitchUniformBuf",
        .usage = rhi::BufferUsage::Uniform,
        .initialData = std::as_bytes(std::span{dummyUbo}),
    })};
    ASSERT_TRUE(uniformBufRes.has_value()) << uniformBufRes.error();

    auto readbackBufRes{device.CreateBuffer({
        .label = "SwitchReadbackBuf",
        .size = sizeof(inputValues),
        .usage = rhi::BufferUsage::MapRead | rhi::BufferUsage::CopyDst,
    })};
    ASSERT_TRUE(readbackBufRes.has_value()) << readbackBufRes.error();

    auto shaderRes{device.CreateShader({
        .label = "SwitchComputeShader",
        .wgsl = kDoubleShaderWgsl,
        .spirv = kDoubleShaderSpirv,
        .validate = true,
    })};
    ASSERT_TRUE(shaderRes.has_value()) << shaderRes.error();

    const std::array<rhi::BindGroupLayoutEntry, 1> bglStorageEntries{{
        rhi::BindGroupLayoutEntry::StorageBuffer(0, rhi::ShaderStage::Compute, /*readOnly=*/false),
    }};
    auto bglStorageRes{device.CreateBindGroupLayout({.label = "SwitchBglStorage", .entries = bglStorageEntries})};
    ASSERT_TRUE(bglStorageRes.has_value());

    const std::array<rhi::BindGroupLayoutEntry, 1> bglUniformEntries{{
        rhi::BindGroupLayoutEntry::UniformBuffer(0, rhi::ShaderStage::Compute),
    }};
    auto bglUniformRes{device.CreateBindGroupLayout({.label = "SwitchBglUniform", .entries = bglUniformEntries})};
    ASSERT_TRUE(bglUniformRes.has_value());

    const std::array<rhi::BindGroupLayoutHandle, 2> twoSetLayouts{{bglStorageRes->Get(), bglUniformRes->Get()}};
    auto plTwoSetsRes{device.CreatePipelineLayout({.label = "SwitchPL2", .bindGroupLayouts = twoSetLayouts})};
    ASSERT_TRUE(plTwoSetsRes.has_value());

    const std::array<rhi::BindGroupLayoutHandle, 1> oneSetLayouts{{bglStorageRes->Get()}};
    auto plOneSetRes{device.CreatePipelineLayout({.label = "SwitchPL1", .bindGroupLayouts = oneSetLayouts})};
    ASSERT_TRUE(plOneSetRes.has_value());

    auto cpTwoSetsRes{device.CreateComputePipeline({
        .label = "SwitchCP2",
        .layout = *plTwoSetsRes,
        .shader = *shaderRes,
        .entryPoint = "cs_main",
    })};
    ASSERT_TRUE(cpTwoSetsRes.has_value());

    auto cpOneSetRes{device.CreateComputePipeline({
        .label = "SwitchCP1",
        .layout = *plOneSetRes,
        .shader = *shaderRes,
        .entryPoint = "cs_main",
    })};
    ASSERT_TRUE(cpOneSetRes.has_value());

    const std::array<rhi::BindGroupEntry, 1> bgStorageEntries{{
        rhi::BindGroupEntry::Buffer(0, *storageBufRes),
    }};
    auto bgStorageRes{device.CreateBindGroup({
        .label = "SwitchBGStorage",
        .layout = *bglStorageRes,
        .entries = bgStorageEntries,
    })};
    ASSERT_TRUE(bgStorageRes.has_value());

    const std::array<rhi::BindGroupEntry, 1> bgUniformEntries{{
        rhi::BindGroupEntry::Buffer(0, *uniformBufRes),
    }};
    auto bgUniformRes{device.CreateBindGroup({
        .label = "SwitchBGUniform",
        .layout = *bglUniformRes,
        .entries = bgUniformEntries,
    })};
    ASSERT_TRUE(bgUniformRes.has_value());

    rhi::CommandEncoder encoder{"MultiPipelineSwitchEncoder"};
    {
        auto cpass{encoder.BeginComputePass({.label = "SwitchComputePass"})};
        cpass.SetPipeline(*cpTwoSetsRes);
        cpass.SetBindGroup(0, *bgStorageRes);
        cpass.SetBindGroup(1, *bgUniformRes);
        cpass.Dispatch(1);
        // Switch from 2-set pipeline layout to 1-set pipeline layout in the same pass without rebinding set 0
        cpass.SetPipeline(*cpOneSetRes);
        cpass.Dispatch(1);
    }
    encoder.CopyBufferToBuffer(*storageBufRes, 0, *readbackBufRes, 0, sizeof(inputValues));
    device.Submit(encoder);

    std::array<uint32_t, 4> outputValues{};
    auto readRes{device.ReadBufferSync(*readbackBufRes, 0, std::as_writable_bytes(std::span{outputValues}))};
    ASSERT_TRUE(readRes.has_value()) << readRes.error();
    EXPECT_EQ(outputValues[0], 43u);
    EXPECT_EQ(outputValues[1], 83u);
    EXPECT_EQ(outputValues[2], 123u);
    EXPECT_EQ(outputValues[3], 163u);

    device.Shutdown();
}

} // namespace

TEST(RhiTest, BackendTypeParsingAndFormatting) {
    EXPECT_EQ(core::ParseBackendType("auto"), core::BackendType::Auto);
    EXPECT_EQ(core::ParseBackendType("VULKAN"), core::BackendType::Vulkan);
    EXPECT_EQ(core::ParseBackendType("vk"), core::BackendType::Vulkan);
    EXPECT_EQ(core::ParseBackendType("WebGPU"), core::BackendType::WebGpu);
    EXPECT_EQ(core::ParseBackendType("wgpu"), core::BackendType::WebGpu);
    EXPECT_FALSE(core::ParseBackendType("directx9").has_value());

    EXPECT_EQ(core::GetBackendTypeName(core::BackendType::Vulkan), "Vulkan");
    EXPECT_EQ(core::GetBackendTypeName(core::BackendType::WebGpu), "WebGPU");
}

TEST(RhiTest, SlotPoolGenerationalAbaSafety) {
    rhi::SlotPool<int, rhi::BufferTag> pool{};
    const rhi::BufferHandle h1{pool.Insert(42)};
    EXPECT_TRUE(h1.IsValid());
    ASSERT_NE(pool.Get(h1), nullptr);
    EXPECT_EQ(*pool.Get(h1), 42);
    EXPECT_EQ(pool.ActiveCount(), 1u);

    const auto removed{pool.Remove(h1)};
    ASSERT_TRUE(removed.has_value());
    EXPECT_EQ(*removed, 42);
    EXPECT_EQ(pool.Get(h1), nullptr);
    EXPECT_EQ(pool.ActiveCount(), 0u);

    // Reusing slot 0 must bump generation so stale h1 cannot access the new object
    const rhi::BufferHandle h2{pool.Insert(99)};
    EXPECT_EQ(h2.index, h1.index);
    EXPECT_NE(h2.generation, h1.generation);
    EXPECT_EQ(pool.Get(h1), nullptr);
    ASSERT_NE(pool.Get(h2), nullptr);
    EXPECT_EQ(*pool.Get(h2), 99);
}

TEST(RhiTest, CommandEncoderDeduplicatesPipelinesAndResetsCleanly) {
    rhi::CommandEncoder encoder{"TestFrameEncoder"};
    EXPECT_TRUE(encoder.Empty());

    const rhi::RenderPipelineHandle pipeA{0u, 1u};
    const rhi::RenderPipelineHandle pipeB{1u, 1u};
    const rhi::BufferHandle vbo{2u, 1u};
    const rhi::TextureViewHandle colorTarget{0u, 1u};

    const std::array<rhi::RenderPassColorAttachment, 1> colors{{
        {.view = colorTarget, .loadOp = rhi::LoadOp::Clear, .storeOp = rhi::StoreOp::Store},
    }};
    {
        auto pass{encoder.BeginRenderPass({.label = "MainPass", .colorAttachments = colors})};
        pass.SetPipeline(pipeA);
        pass.SetPipeline(pipeA); // Redundant bind must be filtered out inline
        pass.SetVertexBuffer(0, vbo);
        pass.Draw(3);
        pass.SetPipeline(pipeB);
        pass.Draw(6);
    }

    ASSERT_EQ(encoder.Commands().size(), 1u);
    const auto* rpRec{std::get_if<rhi::cmd::RenderPassRecord>(&encoder.Commands()[0])};
    ASSERT_NE(rpRec, nullptr);
    // Expected: SetPipeline(A), SetVertexBuffer(0), Draw(3), SetPipeline(B), Draw(6) => 5 commands
    EXPECT_EQ(rpRec->commands.size(), 5u);

    encoder.Reset("NextFrame");
    EXPECT_TRUE(encoder.Empty());
    EXPECT_EQ(encoder.GetLabel(), "NextFrame");
}

TEST(RhiTest, HeadlessWebGpuComputeDispatchAndReadback) {
    RunComputeAndClearParityOnBackend(rhi::BackendType::WebGpu);
}

TEST(RhiTest, HeadlessVulkanComputeDispatchAndReadback) {
    RunComputeAndClearParityOnBackend(rhi::BackendType::Vulkan);
}

TEST(RhiTest, HeadlessWebGpuMultiPipelineBindGroupSwitch) {
    RunMultiPipelineBindGroupSwitchParityOnBackend(rhi::BackendType::WebGpu);
}

TEST(RhiTest, HeadlessVulkanMultiPipelineBindGroupSwitch) {
    RunMultiPipelineBindGroupSwitchParityOnBackend(rhi::BackendType::Vulkan);
}

TEST(RhiTest, RuntimeAutoSelectionAndEnvOverride) {
    setenv("BGL_BACKEND", "webgpu", 1);
    auto wgpuRes{rhi::Device::Create({
        .preferredBackend = rhi::BackendType::Auto,
        .width = 64,
        .height = 64,
        .nativeWindowHandle = nullptr,
    })};
    unsetenv("BGL_BACKEND");
    ASSERT_TRUE(wgpuRes.has_value()) << wgpuRes.error();
    EXPECT_EQ(wgpuRes->GetBackendType(), rhi::BackendType::WebGpu);

    setenv("BGL_BACKEND", "vulkan", 1);
    auto vkRes{rhi::Device::Create({
        .preferredBackend = rhi::BackendType::Auto,
        .width = 64,
        .height = 64,
        .nativeWindowHandle = nullptr,
    })};
    unsetenv("BGL_BACKEND");
    if (vkRes) {
        EXPECT_EQ(vkRes->GetBackendType(), rhi::BackendType::Vulkan);
    }
}

TEST(RhiTest, WebGpuCapabilitiesAndHealth) {
    auto devRes{rhi::Device::Create({
        .preferredBackend = rhi::BackendType::WebGpu,
        .width = 64,
        .height = 64,
        .enableValidation = true,
    })};
    ASSERT_TRUE(devRes.has_value()) << devRes.error();
    rhi::Device dev{std::move(*devRes)};
    EXPECT_GE(dev.Capabilities().maxTextureDimension2D, 2048u);
    EXPECT_GE(dev.Capabilities().minUniformBufferOffsetAlignment, 32u);
    EXPECT_FALSE(dev.IsDeviceLost());
    EXPECT_EQ(dev.GetUncapturedErrorCount(), 0u);
}

TEST(RhiTest, WebGpuWriteBufferPartialAndAlignmentSafety) {
    auto devRes{rhi::Device::Create({
        .preferredBackend = rhi::BackendType::WebGpu,
        .width = 64,
        .height = 64,
        .enableValidation = true,
    })};
    ASSERT_TRUE(devRes.has_value()) << devRes.error();
    rhi::Device dev{std::move(*devRes)};

    const std::array<uint8_t, 12> initData{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    auto bufRes{dev.CreateBuffer({
        .label = "PartialWriteBuf",
        .size = 12,
        .usage = rhi::BufferUsage::CopyDst | rhi::BufferUsage::CopySrc,
        .initialData = std::as_bytes(std::span{initData}),
    })};
    ASSERT_TRUE(bufRes.has_value()) << bufRes.error();
    auto readBufRes{dev.CreateBuffer({
        .label = "PartialReadBuf",
        .size = 12,
        .usage = rhi::BufferUsage::CopyDst | rhi::BufferUsage::MapRead,
    })};
    ASSERT_TRUE(readBufRes.has_value()) << readBufRes.error();

    // Unaligned mid-buffer tail (3 bytes at offset 0 of a 12-byte buffer) must be rejected without corrupting byte 3.
    const std::array<uint8_t, 3> badMid{99, 98, 97};
    dev.WriteBufferBytes(bufRes->Get(), 0, std::as_bytes(std::span{badMid}));

    // Unaligned offset (offset 2) must be rejected cleanly.
    const std::array<uint8_t, 4> badOff{77, 76, 75, 74};
    dev.WriteBufferBytes(bufRes->Get(), 2, std::as_bytes(std::span{badOff}));

    rhi::CommandEncoder enc{"CopyPartial"};
    enc.CopyBufferToBuffer(bufRes->Get(), 0, readBufRes->Get(), 0, 12);
    dev.Submit(enc);
    dev.WaitIdle();

    std::array<uint8_t, 12> out{};
    ASSERT_TRUE(dev.ReadBufferSync(readBufRes->Get(), 0, std::as_writable_bytes(std::span{out})).has_value());
    EXPECT_EQ(out, initData);
    EXPECT_EQ(dev.GetUncapturedErrorCount(), 0u);
}

TEST(RhiTest, WebGpuWriteTextureUnalignedRowPitch) {
    auto devRes{rhi::Device::Create({
        .preferredBackend = rhi::BackendType::WebGpu,
        .width = 64,
        .height = 64,
        .enableValidation = true,
    })};
    ASSERT_TRUE(devRes.has_value()) << devRes.error();
    rhi::Device dev{std::move(*devRes)};

    // 5x3 RGBA8 texture -> unaligned bytesPerRow = 20
    auto texRes{dev.CreateTexture({
        .label = "UnalignedTex5x3",
        .size = {5, 3, 1},
        .format = rhi::Format::RGBA8Unorm,
        .usage = rhi::TextureUsage::CopyDst | rhi::TextureUsage::CopySrc,
    })};
    ASSERT_TRUE(texRes.has_value()) << texRes.error();

    std::vector<uint8_t> pixels(5 * 3 * 4, 0);
    for (uint32_t i{0}; i < 15; ++i) {
        pixels[i * 4 + 0] = static_cast<uint8_t>(10 + i);
        pixels[i * 4 + 1] = static_cast<uint8_t>(20 + i);
        pixels[i * 4 + 2] = static_cast<uint8_t>(30 + i);
        pixels[i * 4 + 3] = 255;
    }
    dev.WriteTexture({.texture = texRes->Get()}, std::as_bytes(std::span{pixels}),
                     {.offset = 0, .bytesPerRow = 20, .rowsPerImage = 3}, {5, 3, 1});

    auto readBufRes{dev.CreateBuffer({
        .label = "TexReadback",
        .size = 256 * 3,
        .usage = rhi::BufferUsage::CopyDst | rhi::BufferUsage::MapRead,
    })};
    ASSERT_TRUE(readBufRes.has_value()) << readBufRes.error();

    rhi::CommandEncoder enc{"CopyTex"};
    enc.CopyTextureToBuffer({.texture = texRes->Get()},
                            {.buffer = readBufRes->Get(), .layout = {.offset = 0, .bytesPerRow = 256, .rowsPerImage = 3}},
                            {5, 3, 1});
    dev.Submit(enc);
    dev.WaitIdle();

    std::vector<uint8_t> readback(256 * 3, 0);
    ASSERT_TRUE(dev.ReadBufferSync(readBufRes->Get(), 0, std::as_writable_bytes(std::span{readback})).has_value());
    for (uint32_t y{0}; y < 3; ++y) {
        for (uint32_t x{0}; x < 5; ++x) {
            const size_t srcIdx{(y * 5 + x) * 4};
            const size_t dstIdx{y * 256 + x * 4};
            EXPECT_EQ(readback[dstIdx + 0], pixels[srcIdx + 0]);
            EXPECT_EQ(readback[dstIdx + 1], pixels[srcIdx + 1]);
            EXPECT_EQ(readback[dstIdx + 2], pixels[srcIdx + 2]);
            EXPECT_EQ(readback[dstIdx + 3], pixels[srcIdx + 3]);
        }
    }
    EXPECT_EQ(dev.GetUncapturedErrorCount(), 0u);
}

TEST(RhiTest, WebGpuMapReadAsyncDestroyBeforeCallbackAndAlignment) {
    auto devRes{rhi::Device::Create({
        .preferredBackend = rhi::BackendType::WebGpu,
        .width = 64,
        .height = 64,
        .enableValidation = true,
    })};
    ASSERT_TRUE(devRes.has_value()) << devRes.error();
    rhi::Device dev{std::move(*devRes)};

    const std::array<uint32_t, 4> data{11, 22, 33, 44};
    auto bufRes{dev.CreateBuffer({
        .label = "AsyncLifetimeBuf",
        .size = 16,
        .usage = rhi::BufferUsage::MapRead | rhi::BufferUsage::CopyDst,
        .initialData = std::as_bytes(std::span{data}),
    })};
    ASSERT_TRUE(bufRes.has_value()) << bufRes.error();

    // Unaligned offset (4) must fail cleanly without validation crash.
    bool badCalled{false};
    bool badOk{true};
    dev.MapReadAsync(bufRes->Get(), 4, 4, [&](bool ok, std::span<const std::byte>) {
        badCalled = true;
        badOk = ok;
    });
    EXPECT_TRUE(badCalled);
    EXPECT_FALSE(badOk);

    // Destroy immediately after MapReadAsync -> must not UAF!
    bool goodCalled{false};
    bool goodOk{false};
    uint32_t firstVal{0};
    dev.MapReadAsync(bufRes->Get(), 0, 16, [&](bool ok, std::span<const std::byte> bytes) {
        goodCalled = true;
        goodOk = ok;
        if (ok && bytes.size() >= 4) {
            std::memcpy(&firstVal, bytes.data(), 4);
        }
    });
    bufRes->Reset();
    dev.Poll(true);
    EXPECT_TRUE(goodCalled);
}

TEST(RhiTest, WebGpuPipelineOverrideConstants) {
    auto devRes{rhi::Device::Create({
        .preferredBackend = rhi::BackendType::WebGpu,
        .width = 64,
        .height = 64,
        .enableValidation = true,
    })};
    ASSERT_TRUE(devRes.has_value()) << devRes.error();
    rhi::Device dev{std::move(*devRes)};

    constexpr const char* kOverrideWgsl = R"(
@id(0) override kScale: u32 = 1u;
@group(0) @binding(0) var<storage, read_write> outBuf: array<u32>;
@compute @workgroup_size(1)
fn cs_main() {
    outBuf[0] = 10u * kScale;
}
)";
    auto shRes{dev.CreateShader({.label = "OverrideCs", .wgsl = kOverrideWgsl, .validate = true})};
    ASSERT_TRUE(shRes.has_value()) << shRes.error();

    const std::array<rhi::BindGroupLayoutEntry, 1> bglEntries{{
        rhi::BindGroupLayoutEntry::StorageBuffer(0, rhi::ShaderStage::Compute, /*readOnly=*/false),
    }};
    auto bglRes{dev.CreateBindGroupLayout({.label = "OverrideBgl", .entries = bglEntries})};
    ASSERT_TRUE(bglRes.has_value()) << bglRes.error();
    const std::array<rhi::BindGroupLayoutHandle, 1> bgls{bglRes->Get()};
    auto plRes{dev.CreatePipelineLayout({.label = "OverridePl", .bindGroupLayouts = bgls})};
    ASSERT_TRUE(plRes.has_value()) << plRes.error();

    const std::array<rhi::ShaderConstant, 1> constants{{{.key = "0", .value = 7.0}}};
    auto cpRes{dev.CreateComputePipeline({
        .label = "OverrideCp",
        .layout = plRes->Get(),
        .shader = shRes->Get(),
        .entryPoint = "cs_main",
        .computeConstants = constants,
    })};
    ASSERT_TRUE(cpRes.has_value()) << cpRes.error();

    auto outBufRes{dev.CreateBuffer({
        .label = "OverrideOut",
        .size = 16,
        .usage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopySrc,
    })};
    ASSERT_TRUE(outBufRes.has_value()) << outBufRes.error();
    auto readBufRes{dev.CreateBuffer({
        .label = "OverrideRead",
        .size = 16,
        .usage = rhi::BufferUsage::CopyDst | rhi::BufferUsage::MapRead,
    })};
    ASSERT_TRUE(readBufRes.has_value()) << readBufRes.error();

    const std::array<rhi::BindGroupEntry, 1> bgEntries{{{.binding = 0, .buffer = outBufRes->Get(), .size = 16}}};
    auto bgRes{dev.CreateBindGroup({.label = "OverrideBg", .layout = bglRes->Get(), .entries = bgEntries})};
    ASSERT_TRUE(bgRes.has_value()) << bgRes.error();

    rhi::CommandEncoder enc{"OverrideEnc"};
    {
        auto cp{enc.BeginComputePass({.label = "OverridePass"})};
        cp.SetPipeline(cpRes->Get());
        cp.SetBindGroup(0, bgRes->Get());
        cp.Dispatch(1, 1, 1);
    }
    enc.CopyBufferToBuffer(outBufRes->Get(), 0, readBufRes->Get(), 0, 16);
    dev.Submit(enc);
    dev.WaitIdle();

    auto valRes{dev.ReadBufferSyncValue<uint32_t>(readBufRes->Get(), 0)};
    ASSERT_TRUE(valRes.has_value()) << valRes.error();
    EXPECT_EQ(*valRes, 70u);
    EXPECT_EQ(dev.GetUncapturedErrorCount(), 0u);
}

TEST(RhiTest, WebGpuIndirectDrawAndClearBuffer) {
    bgl::tests::RenderTestHarness harness{64, 64, rhi::Format::RGBA8Unorm};
    ASSERT_TRUE(harness.Initialize(rhi::BackendType::WebGpu, true)) << harness.LastError();
    auto& dev{harness.Device()};

    constexpr const char* kIndirectWgsl = R"(
@vertex
fn vs_main(@builtin(vertex_index) vid: u32) -> @builtin(position) vec4<f32> {
    var pos = array<vec2<f32>, 3>(
        vec2<f32>(0.0, 0.8),
        vec2<f32>(-0.8, -0.8),
        vec2<f32>(0.8, -0.8)
    );
    return vec4<f32>(pos[vid], 0.0, 1.0);
}
@fragment
fn fs_main() -> @location(0) vec4<f32> {
    return vec4<f32>(0.0, 1.0, 0.0, 1.0);
}
)";
    auto shRes{dev.CreateShader({.label = "IndirectTri", .wgsl = kIndirectWgsl, .validate = true})};
    ASSERT_TRUE(shRes.has_value()) << shRes.error();
    auto plRes{dev.CreatePipelineLayout({.label = "IndirectPl"})};
    ASSERT_TRUE(plRes.has_value()) << plRes.error();
    const std::array<rhi::ColorTargetState, 1> targets{{{.format = rhi::Format::RGBA8Unorm}}};
    auto rpRes{dev.CreateRenderPipeline({
        .label = "IndirectRp",
        .layout = plRes->Get(),
        .vertexShader = shRes->Get(),
        .vertexEntry = "vs_main",
        .fragmentShader = shRes->Get(),
        .fragmentEntry = "fs_main",
        .colorTargets = targets,
    })};
    ASSERT_TRUE(rpRes.has_value()) << rpRes.error();

    // DrawIndirectArgs: {vertexCount=3, instanceCount=1, firstVertex=0, firstInstance=0}
    const std::array<uint32_t, 4> args{3u, 1u, 0u, 0u};
    auto indirectBufRes{dev.CreateBuffer({
        .label = "IndirectArgsBuf",
        .size = 16,
        .usage = rhi::BufferUsage::Indirect | rhi::BufferUsage::CopyDst,
        .initialData = std::as_bytes(std::span{args}),
    })};
    ASSERT_TRUE(indirectBufRes.has_value()) << indirectBufRes.error();

    rhi::CommandEncoder enc{"IndirectEnc"};
    const std::array<rhi::RenderPassColorAttachment, 1> colorAtt{{
        {.view = harness.ColorView(),
         .loadOp = rhi::LoadOp::Clear,
         .storeOp = rhi::StoreOp::Store,
         .clearValue = {0.0f, 0.0f, 0.0f, 1.0f}},
    }};
    {
        auto rp{enc.BeginRenderPass({.label = "IndirectPass", .colorAttachments = colorAtt})};
        rp.SetViewport(0.0f, 0.0f, 64.0f, 64.0f, 0.0f, 1.0f);
        rp.SetPipeline(rpRes->Get());
        rp.DrawIndirect(indirectBufRes->Get(), 0);
    }
    auto pxRes{harness.SubmitAndReadbackRGBA8(enc)};
    ASSERT_TRUE(pxRes.has_value()) << pxRes.error();
    const size_t centerOff{(32u * 64u + 32u) * 4u};
    EXPECT_EQ((*pxRes)[centerOff + 0], 0);
    EXPECT_EQ((*pxRes)[centerOff + 1], 255);
    EXPECT_EQ((*pxRes)[centerOff + 2], 0);
    EXPECT_EQ((*pxRes)[centerOff + 3], 255);
    EXPECT_EQ(dev.GetUncapturedErrorCount(), 0u);
}
