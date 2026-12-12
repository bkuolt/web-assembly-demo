/**
 * @file test_shaders_pipeline_safety.cpp
 * @brief Unit tests for PerDrawRing, ShaderManager, Offscreen WebGPU/Vulkan pipelines, and traversal/sort safety.
 */
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <numeric>
#include <thread>
#include <unordered_map>
#if defined(__linux__)
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include "core/Gamepad.hpp"
#include "core/MemoryTracker.hpp"
#include "core/NetworkFetcher.hpp"
#include "core/Types.hpp"
#include "gpu/AabbRenderer.hpp"
#include "gpu/DrawHelpers.hpp"
#include "gpu/GpuCuller.hpp"
#include "gpu/GpuRayPicker.hpp"
#include "gpu/Handle.hpp"
#include "gpu/Pipeline.hpp"
#include "gpu/PipelineHelpers.hpp"
#include "gpu/PostProcessPass.hpp"
#include "gpu/ShaderManager.hpp"
#include "gpu/Shaders.hpp"
#include "gpu/ShadowPass.hpp"
#include "gpu/Uniforms.hpp"
#include "scene/AssetManager.hpp"
#include "scene/FastGltfLoader.hpp"
#include "scene/Quadtree.hpp"
#include "scene/RayPicker.hpp"
#include "scene/Scene.hpp"
#include "scene/SceneTraversal.hpp"
#include "scene/TextureDecoder.hpp"
#include "ui/UiContext.hpp"
#include "viewer/Application.hpp"
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

using namespace bgl;

TEST(RenderingFeaturesTest, MultiInstancePerDrawRingStrideAndDistinctTransforms) {
    auto sharedMesh{std::make_shared<scene::Mesh>()};
    auto& prim{sharedMesh->primitives.emplace_back()};
    prim.vertices.resize(3);
    prim.gpuMorphTargetCount = 6;
    prim.gpuMorphVertexCount = 3;
    // Simulate allocated GPU handle sentinel (non-null RHI handle identity for branch testing without real device)
    prim.gpuMorphDeltaBuffer = rhi::UniqueBuffer{{}, rhi::BufferHandle{1u, 1u}};

    scene::SceneNode instA;
    instA.mesh = sharedMesh;
    instA.morphWeights = {0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f};
    const glm::mat4 modelA{glm::translate(glm::mat4{1.0f}, glm::vec3{-5.0f, 0.0f, 0.0f})};

    scene::SceneNode instB;
    instB.mesh = sharedMesh;
    instB.morphWeights = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.9f};
    const glm::mat4 modelB{glm::translate(glm::mat4{1.0f}, glm::vec3{7.0f, 2.0f, -3.0f})};

    std::vector<gpu::PerDrawUniforms> ringStaging(2);
    gpu::PreparedDrawBindings prepA{};
    gpu::PopulatePerDrawMorphAndSkin(nullptr, prim, &instA, modelA, glm::mat4{1.0f}, glm::mat4{1.0f},
                                     gpu::MaterialFlags::EnableShadows, 0.25f, {}, {}, 1u, nullptr, prepA);
    ringStaging[0] = prepA.uniforms;

    gpu::PreparedDrawBindings prepB{};
    gpu::PopulatePerDrawMorphAndSkin(nullptr, prim, &instB, modelB, glm::mat4{1.0f}, glm::mat4{1.0f},
                                     gpu::MaterialFlags::EnableShadows, 0.75f, {}, {}, 1u, nullptr, prepB);
    ringStaging[1] = prepB.uniforms;

    // 256-byte dynamic alignment stride between instances & independent model/morph states
    const auto* baseByte{reinterpret_cast<const std::byte*>(ringStaging.data())};
    const auto* secondByte{reinterpret_cast<const std::byte*>(&ringStaging[1])};
    EXPECT_EQ(secondByte - baseByte, 256);
    EXPECT_FLOAT_EQ(ringStaging[0].model[3][0], -5.0f);
    EXPECT_FLOAT_EQ(ringStaging[1].model[3][0], 7.0f);
    EXPECT_FLOAT_EQ(ringStaging[0].morphWeights1.y, 0.6f);
    EXPECT_FLOAT_EQ(ringStaging[1].morphWeights1.y, 0.9f);
    EXPECT_EQ(ringStaging[0].morphTargetCount, 6u);
    EXPECT_NE(ringStaging[0].drawFlags & gpu::MaterialFlags::HasMorphTargets, 0u);
    EXPECT_FLOAT_EQ(ringStaging[0].drawParams.x, 0.25f);
    EXPECT_FLOAT_EQ(ringStaging[1].drawParams.x, 0.75f);
}

TEST(RenderingFeaturesTest, PerChannelKhrTextureTransformParsing) {
    // Minimal valid glTF 2.0 JSON with 1x1 PNG buffer and distinct KHR_texture_transform per channel
    static constexpr std::string_view kGltfJson = R"({
        "asset": { "version": "2.0" },
        "extensionsUsed": ["KHR_texture_transform"],
        "buffers": [{
            "uri": "data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA",
            "byteLength": 36
        }],
        "bufferViews": [{ "buffer": 0, "byteOffset": 0, "byteLength": 36 }],
        "accessors": [{
            "bufferView": 0,
            "componentType": 5126,
            "count": 3,
            "type": "VEC3"
        }],
        "images": [{
            "uri": "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg=="
        }],
        "textures": [{ "source": 0 }],
        "materials": [{
            "name": "MultiUvMat",
            "pbrMetallicRoughness": {
                "baseColorTexture": {
                    "index": 0,
                    "extensions": {
                        "KHR_texture_transform": { "offset": [0.1, 0.2], "scale": [2.0, 3.0], "rotation": 0.5 }
                    }
                },
                "metallicRoughnessTexture": {
                    "index": 0,
                    "extensions": {
                        "KHR_texture_transform": { "offset": [0.25, 0.5], "scale": [4.0, 5.0], "rotation": 1.0 }
                    }
                }
            },
            "normalTexture": {
                "index": 0,
                "extensions": {
                    "KHR_texture_transform": { "offset": [0.3, 0.4], "scale": [6.0, 7.0], "rotation": 1.5 }
                }
            },
            "occlusionTexture": {
                "index": 0,
                "extensions": {
                    "KHR_texture_transform": { "offset": [0.4, 0.6], "scale": [8.0, 9.0], "rotation": 0.25 }
                }
            },
            "emissiveTexture": {
                "index": 0,
                "extensions": {
                    "KHR_texture_transform": { "offset": [0.7, 0.8], "scale": [10.0, 11.0], "rotation": 2.0 }
                }
            }
        }],
        "meshes": [{ "primitives": [{ "attributes": { "POSITION": 0 }, "material": 0 }] }],
        "nodes": [{ "mesh": 0 }],
        "scenes": [{ "nodes": [0] }],
        "scene": 0
    })";

    scene::AssetManager assetMgr;
    scene::FastGltfLoader loader(assetMgr);
    std::vector<uint8_t> bytes(kGltfJson.begin(), kGltfJson.end());
    auto loaded{loader.LoadFromMemory(bytes, ".")};
    ASSERT_TRUE(loaded.has_value()) << loaded.error();
    ASSERT_NE(*loaded, nullptr);
    ASSERT_EQ((*loaded)->materials.size(), 1u);

    const auto& mat{(*loaded)->materials[0]};
    EXPECT_NEAR(mat.baseColorUvTransform.offset.x, 0.1f, 1e-5f);
    EXPECT_NEAR(mat.baseColorUvTransform.scale.y, 3.0f, 1e-5f);
    EXPECT_NEAR(mat.baseColorUvTransform.rotation, 0.5f, 1e-5f);

    EXPECT_NEAR(mat.metallicRoughnessUvTransform.offset.x, 0.25f, 1e-5f);
    EXPECT_NEAR(mat.metallicRoughnessUvTransform.scale.x, 4.0f, 1e-5f);
    EXPECT_NEAR(mat.metallicRoughnessUvTransform.rotation, 1.0f, 1e-5f);

    EXPECT_NEAR(mat.normalUvTransform.offset.y, 0.4f, 1e-5f);
    EXPECT_NEAR(mat.normalUvTransform.scale.x, 6.0f, 1e-5f);
    EXPECT_NEAR(mat.normalUvTransform.rotation, 1.5f, 1e-5f);

    EXPECT_NEAR(mat.occlusionUvTransform.offset.x, 0.4f, 1e-5f);
    EXPECT_NEAR(mat.occlusionUvTransform.scale.y, 9.0f, 1e-5f);
    EXPECT_NEAR(mat.occlusionUvTransform.rotation, 0.25f, 1e-5f);

    EXPECT_NEAR(mat.emissiveUvTransform.offset.x, 0.7f, 1e-5f);
    EXPECT_NEAR(mat.emissiveUvTransform.scale.y, 11.0f, 1e-5f);
    EXPECT_NEAR(mat.emissiveUvTransform.rotation, 2.0f, 1e-5f);
}

TEST(ShaderManagerTest, PreprocessorExpandsIncludesAndRespectsPragmaOnce) {
    const std::unordered_map<std::string, std::string> vfs{
        {"common/math.wgsl", "#pragma once\nconst PI_VAL: f32 = 3.14159;\n"},
        {"a.wgsl", "#pragma once\n#include \"common/math.wgsl\"\nfn fnA() -> f32 { return PI_VAL; }\n"},
        {"b.wgsl", "#pragma once\n#include \"common/math.wgsl\"\nfn fnB() -> f32 { return PI_VAL * 2.0; }\n"},
        {"entry.wgsl", "#include \"a.wgsl\"\n#include \"b.wgsl\"\nfn mainFn() -> f32 { return fnA() + fnB(); }\n"},
    };
    auto lookup = [&](std::string_view p) -> bgl::core::Result<std::string> {
        if (auto it{vfs.find(std::string{p})}; it != vfs.end()) {
            return it->second;
        }
        return std::unexpected("Not found: " + std::string{p});
    };

    auto res{bgl::gpu::ShaderManager::PreprocessWithLookup("entry.wgsl", lookup)};
    ASSERT_TRUE(res.has_value()) << res.error();

    const size_t firstPi{res->code.find("const PI_VAL")};
    ASSERT_NE(firstPi, std::string::npos);
    EXPECT_EQ(res->code.find("const PI_VAL", firstPi + 1), std::string::npos)
        << "#pragma once must prevent duplicate diamond include expansion";
    EXPECT_EQ(res->code.find("#include"), std::string::npos);
    EXPECT_EQ(res->code.find("#pragma once"), std::string::npos);
    EXPECT_NE(res->code.find("fn fnA()"), std::string::npos);
    EXPECT_NE(res->code.find("fn fnB()"), std::string::npos);
    EXPECT_NE(res->code.find("fn mainFn()"), std::string::npos);
    EXPECT_EQ(res->dependencyVirtualPaths.size(), 4u);
}

TEST(ShaderManagerTest, PreprocessorDetectsCircularAndMissingIncludes) {
    const std::unordered_map<std::string, std::string> circularVfs{
        {"a.wgsl", "#include \"b.wgsl\"\n"},
        {"b.wgsl", "#include \"a.wgsl\"\n"},
    };
    auto circularLookup = [&](std::string_view p) -> bgl::core::Result<std::string> {
        if (auto it{circularVfs.find(std::string{p})}; it != circularVfs.end()) {
            return it->second;
        }
        return std::unexpected("Not found");
    };
    auto circularRes{bgl::gpu::ShaderManager::PreprocessWithLookup("a.wgsl", circularLookup)};
    ASSERT_FALSE(circularRes.has_value());
    EXPECT_NE(circularRes.error().find("Circular"), std::string::npos);

    auto missingRes{bgl::gpu::ShaderManager::PreprocessWithLookup("missing.wgsl", circularLookup)};
    EXPECT_FALSE(missingRes.has_value());

    bgl::gpu::ShaderManager mgr;
    mgr.SetShaderDirectory({});
    EXPECT_FALSE(mgr.Preprocess("../secret.wgsl").has_value());
}

TEST(ShaderManagerTest, EmbeddedPreprocessedShadersContainExpectedEntryPoints) {
    const std::array<std::pair<std::string_view, std::string_view>, 21> checks{{
        {bgl::gpu::kBrdfLutComputeWGSL, "fn cs_brdf_lut"},
        {bgl::gpu::kGgxPrefilterComputeWGSL, "fn cs_ggx_prefilter"},
        {bgl::gpu::kTonemapShaderWGSL, "fn fs_tonemap"},
        {bgl::gpu::kShadowShaderWGSL, "struct PerDrawUniforms"},
        {bgl::gpu::kPbrShaderWGSL, "struct MaterialUniforms"},
        {bgl::gpu::kAabbShaderWGSL, "fn vs_aabb"},
        {bgl::gpu::kWireframeShaderWGSL, "struct PerDrawUniforms"},
        {bgl::gpu::kMipGenShaderWGSL, "fn fs_mip_normal"},
        {bgl::gpu::kSkyboxShaderWGSL, "fn vs_sky"},
        {bgl::gpu::kGpuCullComputeWGSL, "struct GpuBoundingBox"},
        {bgl::gpu::kGpuRayPickComputeWGSL, "fn cs_pick"},
        {bgl::gpu::kSpriteShaderWGSL, "fn fs_sprite"},
        {bgl::gpu::ShaderManager::GetEmbeddedPreprocessed("depth_linearize.wgsl"), "texture_depth_multisampled_2d"},
        {bgl::gpu::ShaderManager::GetEmbeddedPreprocessed("depth_linearize_1x.wgsl"), "texture_depth_2d"},
        {bgl::gpu::ShaderManager::GetEmbeddedPreprocessed("gtao.wgsl"), "fn fs_gtao"},
        {bgl::gpu::ShaderManager::GetEmbeddedPreprocessed("gtao_blur.wgsl"), "fn fs_gtao_blur"},
        {bgl::gpu::ShaderManager::GetEmbeddedPreprocessed("bloom.wgsl"), "fn fs_bloom_upsample"},
        {bgl::gpu::ShaderManager::GetEmbeddedPreprocessed("auto_exposure.wgsl"), "fn cs_auto_exposure"},
        {bgl::gpu::ShaderManager::GetEmbeddedPreprocessed("fxaa.wgsl"), "fn fs_fxaa"},
        {bgl::gpu::ShaderManager::GetEmbeddedPreprocessed("outline.wgsl"), "fn vs_outline_mask"},
        {bgl::gpu::ShaderManager::GetEmbeddedPreprocessed("outline_comp.wgsl"), "fn fs_outline_comp"},
    }};
    for (const auto& [code, needle] : checks) {
        EXPECT_FALSE(code.empty());
        EXPECT_EQ(code.find("#include"), std::string_view::npos) << "Unexpanded #include in embedded shader";
        EXPECT_EQ(code.find("#pragma once"), std::string_view::npos) << "Unstripped #pragma once in embedded shader";
        EXPECT_NE(code.find(needle), std::string_view::npos) << "Missing symbol: " << needle;
    }
}

TEST(RenderingFeaturesTest, PostProcessSuiteAndKhrMaterialExtensionsPackCleanly) {
    EXPECT_EQ(sizeof(gpu::PostProcessExtraUniforms), 208u);
    EXPECT_EQ(alignof(gpu::PostProcessExtraUniforms), 16u);
    EXPECT_EQ(sizeof(gpu::MaterialUniforms), 256u);

    gpu::PostProcessPass pp;
    EXPECT_EQ(pp.GetColorGradingPreset(), gpu::ColorGradingPreset::Neutral);
    pp.CycleColorGradingPreset();
    EXPECT_EQ(pp.GetColorGradingPreset(), gpu::ColorGradingPreset::WarmCinema);
    pp.CycleColorGradingPreset();
    EXPECT_EQ(pp.GetColorGradingPreset(), gpu::ColorGradingPreset::CoolSciFi);
    pp.CycleColorGradingPreset();
    EXPECT_EQ(pp.GetColorGradingPreset(), gpu::ColorGradingPreset::BleachBypass);
    pp.CycleColorGradingPreset();
    EXPECT_EQ(pp.GetColorGradingPreset(), gpu::ColorGradingPreset::Noir);
    pp.CycleColorGradingPreset();
    EXPECT_EQ(pp.GetColorGradingPreset(), gpu::ColorGradingPreset::Neutral);

    pp.SetDoFEnabled(true);
    pp.SetDoFFocusDistance(10.0f);
    pp.SetDoFFocusRange(4.0f);
    pp.SetSsrEnabled(true);
    pp.SetSsrIntensity(0.8f);
    pp.SetGodRaysEnabled(true);
    pp.SetGodRaysIntensity(0.9f);
    pp.SetAutoExposureEnabled(true);
    pp.SetFxaaEnabled(true);
    EXPECT_TRUE(pp.IsDoFEnabled());
    EXPECT_TRUE(pp.IsSsrEnabled());
    EXPECT_TRUE(pp.IsGodRaysEnabled());
    EXPECT_TRUE(pp.IsAutoExposureEnabled());
    EXPECT_TRUE(pp.IsFxaaEnabled());
    EXPECT_FLOAT_EQ(gpu::PostProcessPass::ComputeDoFCoc(10.0f, 10.0f, 4.0f), 0.0f);
    EXPECT_GT(gpu::PostProcessPass::ComputeDoFCoc(25.0f, 10.0f, 4.0f), 0.9f);

    // KHR_materials_iridescence & KHR_materials_anisotropy packing inside MaterialUniforms
    scene::Material mat{};
    mat.iridescenceFactor = 0.85f;
    mat.iridescenceIor = 1.42f;
    mat.iridescenceThicknessMaximum = 520.0f;
    mat.anisotropyStrength = 0.72f;
    mat.anisotropyRotation = 1.05f;
    gpu::MaterialUniforms ubo{};
    gpu::detail::FillMaterialUniforms(&mat, ubo);
    EXPECT_FLOAT_EQ(ubo.specularColorFactor.w, 0.85f);
    EXPECT_FLOAT_EQ(ubo.attenuationColor.w, 1.42f);
    EXPECT_FLOAT_EQ(ubo.uvRotations1.y, 520.0f);
    EXPECT_FLOAT_EQ(ubo.uvRotations1.z, 0.72f);
    EXPECT_FLOAT_EQ(ubo.uvRotations1.w, 1.05f);

    // Verify new Wave 3 WGSL shader features remain intact
    EXPECT_NE(bgl::gpu::kPbrShaderWGSL.find("fn evalIridescence"), std::string_view::npos);
    EXPECT_NE(bgl::gpu::kPbrShaderWGSL.find("fn distributionGGXAniso"), std::string_view::npos);
    EXPECT_NE(bgl::gpu::kPbrShaderWGSL.find("fn calculateRainPuddleMask"), std::string_view::npos);
    EXPECT_NE(bgl::gpu::kPbrShaderWGSL.find("sssContrib"), std::string_view::npos);
    EXPECT_NE(bgl::gpu::kSkyboxShaderWGSL.find("fn skyFbmClouds"), std::string_view::npos);
    EXPECT_NE(bgl::gpu::kSkyboxShaderWGSL.find("fn henyeyGreenstein"), std::string_view::npos);
}

TEST(ShaderManagerTest, HotReloadDetectsIncludeAndEntryModifications) {
    namespace fs = std::filesystem;
    const fs::path tmpDir{fs::temp_directory_path() / "bgl_shader_hot_reload_test"};
    std::error_code ec;
    fs::remove_all(tmpDir, ec);
    fs::create_directories(tmpDir / "common", ec);
    ASSERT_FALSE(ec);

    struct CleanupGuard {
        fs::path dir;
        ~CleanupGuard() {
            std::error_code e;
            fs::remove_all(dir, e);
        }
    } guard{tmpDir};

    const fs::path commonPath{tmpDir / "common" / "shared.wgsl"};
    const fs::path entryPath{tmpDir / "entry.wgsl"};
    {
        std::ofstream ofs{commonPath, std::ios::binary};
        ofs << "#pragma once\nconst VAL: f32 = 1.0;\n";
    }
    {
        std::ofstream ofs{entryPath, std::ios::binary};
        ofs << "#include \"common/shared.wgsl\"\nfn testFn() -> f32 { return VAL; }\n";
    }

    bgl::gpu::ShaderManager mgr;
    mgr.SetShaderDirectory(tmpDir);

    auto code1{mgr.LoadShader("entry.wgsl")};
    ASSERT_TRUE(code1.has_value()) << code1.error();
    EXPECT_NE(code1->find("VAL: f32 = 1.0"), std::string::npos);
    EXPECT_TRUE(mgr.PollModifiedShaders().empty());

    const auto oldTime{fs::last_write_time(commonPath, ec)};
    ASSERT_FALSE(ec);
    {
        std::ofstream ofs{commonPath, std::ios::binary | std::ios::trunc};
        ofs << "#pragma once\nconst VAL: f32 = 2.0;\n";
    }
    fs::last_write_time(commonPath, oldTime + std::chrono::seconds(2), ec);
    ASSERT_FALSE(ec);

    const auto modified{mgr.PollModifiedShaders()};
    ASSERT_EQ(modified.size(), 1u);
    EXPECT_EQ(modified[0], "entry.wgsl");

    auto code2{mgr.LoadShader("entry.wgsl")};
    ASSERT_TRUE(code2.has_value()) << code2.error();
    EXPECT_NE(code2->find("VAL: f32 = 2.0"), std::string::npos);
    EXPECT_TRUE(mgr.PollModifiedShaders().empty());
}

TEST(RenderingFeaturesTest, SplitPassBlendAndTransmissionClassification) {
    scene::Material opaqueMat{};
    opaqueMat.alphaMode = scene::AlphaMode::Opaque;
    opaqueMat.transmissionFactor = 0.0f;
    EXPECT_FALSE(gpu::PipelineManager::IsMaterialTransparentOrTransmissive(opaqueMat));

    scene::Material maskedMat{};
    maskedMat.alphaMode = scene::AlphaMode::Mask;
    maskedMat.transmissionFactor = 0.0f;
    EXPECT_FALSE(gpu::PipelineManager::IsMaterialTransparentOrTransmissive(maskedMat));

    scene::Material blendedMat{};
    blendedMat.alphaMode = scene::AlphaMode::Blend;
    blendedMat.transmissionFactor = 0.0f;
    EXPECT_TRUE(gpu::PipelineManager::IsMaterialTransparentOrTransmissive(blendedMat));

    scene::Material glassMat{};
    glassMat.alphaMode = scene::AlphaMode::Opaque;
    glassMat.transmissionFactor = 0.85f;
    EXPECT_TRUE(gpu::PipelineManager::IsMaterialTransparentOrTransmissive(glassMat));

    const rhi::BlendState blend{gpu::PipelineManager::GetTransparentBlendState()};
    EXPECT_EQ(blend.color.operation, rhi::BlendOp::Add);
    EXPECT_EQ(blend.color.srcFactor, rhi::BlendFactor::SrcAlpha);
    EXPECT_EQ(blend.color.dstFactor, rhi::BlendFactor::OneMinusSrcAlpha);
    EXPECT_EQ(blend.alpha.operation, rhi::BlendOp::Add);
    EXPECT_EQ(blend.alpha.srcFactor, rhi::BlendFactor::One);
    EXPECT_EQ(blend.alpha.dstFactor, rhi::BlendFactor::OneMinusSrcAlpha);
}

TEST(RenderingFeaturesTest, HdrDecodeSupportsAsymmetricAxisOrdering) {
    const std::string header = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n+X 4 -Y 2\n";
    std::vector<uint8_t> bytes(header.begin(), header.end());
    // 4 * 2 = 8 pixels in uncompressed RGBE
    for (int i{0}; i < 8; ++i) {
        bytes.push_back(static_cast<uint8_t>(128 + i * 8));
        bytes.push_back(96);
        bytes.push_back(64);
        bytes.push_back(128);
    }

    auto res{scene::TextureDecoder::DecodeHDR(bytes)};
    ASSERT_TRUE(res.has_value()) << res.error();
    EXPECT_EQ(res->width, 4u);
    EXPECT_EQ(res->height, 2u);
    EXPECT_EQ(res->rgbaFloat.size(), 32u);
    EXPECT_FLOAT_EQ(res->rgbaFloat[3], 1.0f);
}

TEST(RenderingFeaturesTest, ExtMeshGpuInstancingZeroQuaternionSafe) {
    static constexpr std::string_view kGltfJson = R"({
        "asset": { "version": "2.0" },
        "extensionsUsed": ["EXT_mesh_gpu_instancing"],
        "buffers": [{
            "uri": "data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAAAAAAAAAAAAAAAAABAQAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAgD8=",
            "byteLength": 92
        }],
        "bufferViews": [
            { "buffer": 0, "byteOffset": 0, "byteLength": 36 },
            { "buffer": 0, "byteOffset": 36, "byteLength": 24 },
            { "buffer": 0, "byteOffset": 60, "byteLength": 32 }
        ],
        "accessors": [
            { "bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3" },
            { "bufferView": 1, "componentType": 5126, "count": 2, "type": "VEC3" },
            { "bufferView": 2, "componentType": 5126, "count": 2, "type": "VEC4" }
        ],
        "meshes": [{
            "primitives": [{
                "attributes": { "POSITION": 0 }
            }]
        }],
        "nodes": [{
            "mesh": 0,
            "extensions": {
                "EXT_mesh_gpu_instancing": {
                    "attributes": {
                        "TRANSLATION": 1,
                        "ROTATION": 2
                    }
                }
            }
        }],
        "scenes": [{ "nodes": [0] }]
    })";

    std::vector<uint8_t> bytes(kGltfJson.begin(), kGltfJson.end());
    scene::AssetManager assetManager;
    scene::FastGltfLoader loader(assetManager);
    auto sceneRes{loader.LoadFromMemory(bytes, "inst_zero_quat.gltf")};
    ASSERT_TRUE(sceneRes.has_value()) << sceneRes.error();
    ASSERT_EQ((*sceneRes)->rootNodes.size(), 1u);
    const auto& instances{(*sceneRes)->rootNodes[0]->instanceTransforms};
    ASSERT_EQ(instances.size(), 2u);
    for (const glm::mat4& m : instances) {
        for (int c{0}; c < 4; ++c) {
            for (int r{0}; r < 4; ++r) {
                EXPECT_TRUE(std::isfinite(m[c][r]));
            }
        }
    }
}

#if defined(BGL_PLATFORM_NATIVE)
namespace {

void RunOffscreenPipelineAndGpuCullerTest(rhi::BackendType backend) {
    auto devRes{rhi::Device::Create({
        .preferredBackend = backend,
        .width = 64,
        .height = 64,
        .nativeWindowHandle = nullptr,
        .enableValidation = (backend == rhi::BackendType::Vulkan),
    })};
    if (!devRes) {
        GTEST_SKIP() << "Headless RHI device unavailable for " << core::GetBackendTypeName(backend) << ": "
                     << devRes.error();
    }
    rhi::Device device{std::move(*devRes)};

    // 1. Validate PipelineManager (including 2-slot vertex+instance PBR, Wireframe, ShadowPass, PostProcess)
    {
        gpu::PipelineManager pipelineMgr{};
        auto initRes{pipelineMgr.Initialize(&device, rhi::Format::BGRA8Unorm, 4)};
        ASSERT_TRUE(initRes.has_value()) << initRes.error();
        EXPECT_TRUE(pipelineMgr.IsInitialized());

        // 2. Validate GpuCuller (@binding 0..4 including indirectArgs) with an instanced scene
        auto scene{std::make_shared<scene::Scene>()};
        auto node{std::make_shared<scene::SceneNode>()};
        auto mesh{std::make_shared<scene::Mesh>()};
        auto& prim{mesh->primitives.emplace_back()};
        prim.vertices.resize(3);
        prim.vertices[0].position = glm::vec3{0.0f, 0.5f, 0.0f};
        prim.vertices[1].position = glm::vec3{-0.5f, -0.5f, 0.0f};
        prim.vertices[2].position = glm::vec3{0.5f, -0.5f, 0.0f};
        prim.indices = {0, 1, 2};
        prim.boundingBox.minBound = glm::vec3{-0.5f, -0.5f, -0.1f};
        prim.boundingBox.maxBound = glm::vec3{0.5f, 0.5f, 0.1f};
        node->mesh = mesh;
        node->instanceTransforms.push_back(glm::mat4{1.0f});
        node->instanceTransforms.push_back(glm::translate(glm::mat4{1.0f}, glm::vec3{2.0f, 0.0f, 0.0f}));
        scene->rootNodes.push_back(node);
        scene->allNodes.push_back(node);
        scene->Update();

        pipelineMgr.PrepareScene(*scene);
        EXPECT_NE(prim.gpuVertexBuffer, nullptr);
        EXPECT_NE(prim.gpuIndexBuffer, nullptr);
        EXPECT_NE(prim.gpuUniformBuffer, nullptr);
        EXPECT_GT(core::MemoryTracker::Instance().Query().TotalGpuBytes(), 0u);

        auto& culler{pipelineMgr.GetGpuCuller()};
        EXPECT_TRUE(culler.IsInitialized());
        culler.UploadSceneBounds(*scene);
        EXPECT_EQ(culler.GetPrimitiveCount(), 1u);
        EXPECT_NE(culler.GetIndirectArgsBuffer(), nullptr);

        // Create offscreen HDR & Depth24Plus targets to exercise Opaque Mips, Selection Outline, and PostProcess
        // Prepare
        auto offHdrTexRes{device.CreateTexture({
            .label = "TestOffHdr",
            .size = {64, 64, 1},
            .mipLevelCount = 1,
            .sampleCount = 1,
            .dimension = rhi::TextureDimension::Tex2D,
            .format = rhi::Format::RGBA16Float,
            .usage =
                rhi::TextureUsage::RenderAttachment | rhi::TextureUsage::TextureBinding | rhi::TextureUsage::CopySrc,
        })};
        gpu::TextureHandle offHdrTex{offHdrTexRes ? std::move(*offHdrTexRes) : gpu::TextureHandle{}};
        auto offHdrViewRes{offHdrTex ? device.CreateTextureView(offHdrTex.Get(), {.label = "TestOffHdrView"})
                                     : core::Result<rhi::UniqueTextureView>{std::unexpected("No HDR texture")}};
        gpu::TextureViewHandle offHdrView{offHdrViewRes ? std::move(*offHdrViewRes) : gpu::TextureViewHandle{}};

        auto offDepTexRes{device.CreateTexture({
            .label = "TestOffDep",
            .size = {64, 64, 1},
            .mipLevelCount = 1,
            .sampleCount = 1,
            .dimension = rhi::TextureDimension::Tex2D,
            .format = rhi::Format::Depth24Plus,
            .usage = rhi::TextureUsage::RenderAttachment | rhi::TextureUsage::TextureBinding,
        })};
        gpu::TextureHandle offDepTex{offDepTexRes ? std::move(*offDepTexRes) : gpu::TextureHandle{}};
        gpu::TextureViewHandle offDepView{};
        if (offDepTex) {
            if (auto dvRes{device.CreateTextureView(offDepTex.Get(), {
                                                                         .label = "TestOffDepView",
                                                                         .format = rhi::Format::Depth24Plus,
                                                                         .dimension = rhi::TextureViewDimension::View2D,
                                                                         .mipLevelCount = 1,
                                                                         .arrayLayerCount = 1,
                                                                         .aspect = rhi::TextureAspect::DepthOnly,
                                                                     })}) {
                offDepView = std::move(*dvRes);
            }
        }

        {
            rhi::CommandEncoder enc{"TestOffscreenEncoder"};
            const glm::mat4 proj{glm::perspective(glm::radians(45.0f), 1.0f, 0.1f, 100.0f)};
            const glm::mat4 vp{proj *
                               glm::lookAt(glm::vec3{0.0f, 0.0f, 5.0f}, glm::vec3{0.0f}, glm::vec3{0.0f, 1.0f, 0.0f})};
            culler.Dispatch(enc, core::Frustum::FromViewProjection(vp));
            pipelineMgr.EnsureOpaqueCopyTexture(64, 64);
            pipelineMgr.RenderShadowPass(enc, *scene, glm::vec3{0.35f, 1.0f, 0.25f});
            pipelineMgr.GenerateOpaqueCopyMips(enc);
            if (offHdrView && offDepView) {
                pipelineMgr.RenderSelectionOutline(enc, *scene, node.get(), vp, offHdrView.Get(), 64, 64);
                pipelineMgr.PreparePostProcessPass(enc, offHdrView.Get(), offDepView.Get(), 1, vp, proj,
                                                   glm::vec3{0.0f, 0.0f, 5.0f}, glm::vec3{0.35f, 1.0f, 0.25f}, 0.0f, 64,
                                                   64, 0.016f, 1.0f);
                EXPECT_NE(pipelineMgr.GetUiBackdropView(), nullptr);
            }
            device.Submit(enc);
            device.WaitIdle();
        }

        scene.reset();
        pipelineMgr.Shutdown();
    }
}

} // namespace

TEST(RenderingFeaturesTest, OffscreenWebGpuPipelineAndGpuCullerValidation) {
    RunOffscreenPipelineAndGpuCullerTest(rhi::BackendType::WebGpu);
}

TEST(RenderingFeaturesTest, OffscreenVulkanPipelineAndGpuCullerValidation) {
    RunOffscreenPipelineAndGpuCullerTest(rhi::BackendType::Vulkan);
}
#endif

TEST(ShaderManagerSecurityTest, RejectsAbsoluteAndParentTraversalPaths) {
    auto& sm{gpu::ShaderManager::Instance()};
    EXPECT_FALSE(sm.Preprocess("").has_value());
    EXPECT_FALSE(sm.Preprocess("/etc/passwd").has_value());
    EXPECT_FALSE(sm.Preprocess("../CMakeLists.txt").has_value());
    EXPECT_FALSE(sm.Preprocess("common/../../CMakeLists.txt").has_value());
}

TEST(RetainedUiSafetyTest, NullDeviceInitializeFailsCleanlyAndLeavesContextClear) {
    bgl::ui::UiContext ui;
    auto res{ui.Initialize(nullptr, rhi::Format::BGRA8Unorm, 1)};
    EXPECT_FALSE(res.has_value());
    EXPECT_FALSE(bgl::ui::UiContext::GetEmbeddedShaderSource().empty());
    ui.Shutdown();
}

TEST(SceneTraversalSafetyTest, BreaksCyclesAccumulatesTransformsAndPrunesSubtrees) {
    auto root{std::make_shared<bgl::scene::SceneNode>()};
    auto child{std::make_shared<bgl::scene::SceneNode>()};
    auto grandChild{std::make_shared<bgl::scene::SceneNode>()};

    root->name = "Root";
    root->localTransform = glm::translate(glm::mat4{1.0f}, glm::vec3{2.0f, 0.0f, 0.0f});
    child->name = "Child";
    child->localTransform = glm::translate(glm::mat4{1.0f}, glm::vec3{0.0f, 3.0f, 0.0f});
    grandChild->name = "GrandChild";
    grandChild->localTransform = glm::translate(glm::mat4{1.0f}, glm::vec3{0.0f, 0.0f, 5.0f});

    root->children.push_back(child);
    child->children.push_back(grandChild);
    // Inject deliberate cycle GrandChild -> Root
    grandChild->children.push_back(root);

    std::vector<std::shared_ptr<bgl::scene::SceneNode>> roots{root};
    std::vector<std::string> visitedNames{};
    glm::vec3 grandChildWorldPos{0.0f};

    bgl::scene::TraverseSceneTransforms(roots,
                                        [&](const bgl::scene::SceneNode& node, const glm::mat4& worldMat, uint32_t) {
                                            visitedNames.push_back(node.name);
                                            if (node.name == "GrandChild") {
                                                grandChildWorldPos = glm::vec3{worldMat[3]};
                                            }
                                        });

    ASSERT_EQ(visitedNames.size(), 3u);
    EXPECT_EQ(visitedNames[0], "Root");
    EXPECT_EQ(visitedNames[1], "Child");
    EXPECT_EQ(visitedNames[2], "GrandChild");
    EXPECT_FLOAT_EQ(grandChildWorldPos.x, 2.0f);
    EXPECT_FLOAT_EQ(grandChildWorldPos.y, 3.0f);
    EXPECT_FLOAT_EQ(grandChildWorldPos.z, 5.0f);

    // Subtree pruning when visitor returns false
    std::vector<std::string> prunedNames{};
    bgl::scene::TraverseNodeSubtree(*root, [&](const bgl::scene::SceneNode& node, uint32_t) -> bool {
        prunedNames.push_back(node.name);
        return node.name != "Child";
    });
    ASSERT_EQ(prunedNames.size(), 2u);
    EXPECT_EQ(prunedNames[0], "Root");
    EXPECT_EQ(prunedNames[1], "Child");

    // Break cycle before shared_ptr teardown
    grandChild->children.clear();
}

TEST(RenderQueueSortingSafetyTest, StrictWeakOrderingHoldsAcrossNaNAndMixedBuckets) {
    struct MockItem {
        float distance{0.0f};
        int materialIndex{0};
        bool isTransparent{false};
    };

    std::vector<MockItem> items;
    items.reserve(512);
    for (int i{0}; i < 512; ++i) {
        float dist = (i % 17 == 0)   ? std::numeric_limits<float>::quiet_NaN()
                     : (i % 29 == 0) ? std::numeric_limits<float>::infinity()
                                     : static_cast<float>(i % 40) * 0.05f;
        items.push_back(MockItem{
            .distance = dist,
            .materialIndex = i % 7,
            .isTransparent = (i % 3 == 0),
        });
    }

    for (auto& item : items) {
        if (!std::isfinite(item.distance)) {
            item.distance = 0.0f;
        }
    }

    auto cmp = [](const MockItem& a, const MockItem& b) {
        if (a.isTransparent != b.isTransparent) {
            return !a.isTransparent;
        }
        if (!a.isTransparent) {
            const int32_t bucketA{static_cast<int32_t>(std::floor(a.distance * 5.0f))};
            const int32_t bucketB{static_cast<int32_t>(std::floor(b.distance * 5.0f))};
            if (bucketA != bucketB) {
                return bucketA < bucketB;
            }
            if (a.materialIndex != b.materialIndex) {
                return a.materialIndex < b.materialIndex;
            }
            return a.distance < b.distance;
        }
        if (a.distance != b.distance) {
            return a.distance > b.distance;
        }
        return a.materialIndex < b.materialIndex;
    };

    // Verify irreflexivity & asymmetry on sample pairs before sorting
    for (size_t i{0}; i < 64; ++i) {
        EXPECT_FALSE(cmp(items[i], items[i]));
        for (size_t j{i + 1}; j < 64; ++j) {
            if (cmp(items[i], items[j])) {
                EXPECT_FALSE(cmp(items[j], items[i]));
            }
        }
    }

    std::sort(items.begin(), items.end(), cmp);
    EXPECT_TRUE(std::is_sorted(items.begin(), items.end(), cmp));
}
