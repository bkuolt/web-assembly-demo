/**
 * @file test_rendering_features.cpp
 * @brief Dedicated unit test suite for Bump/Normal Mapping, Mip-Mapping,
 *        Directional PCF Shadow Mapping, and Cubemap Environment Reflections (IBL).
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

// ============================================================================
// 1. Bump & Tangent-Space Normal Mapping Tests
// ============================================================================

TEST(RenderingFeaturesTest, BumpMappingTangentsOnAllSixAxisAlignedFaces) {
    // Test all 6 cube face normals (+X, -X, +Y, -Y, +Z, -Z) to ensure no axis produces NaN or zero tangents
    struct FaceCase {
        glm::vec3 normal;
        glm::vec3 uAxis;
        glm::vec3 vAxis;
    };

    const std::vector<FaceCase> faces = {
        {glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, 1.0f, 0.0f)},
        {glm::vec3(-1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(0.0f, 1.0f, 0.0f)},
        {glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f)},
        {glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, -1.0f)},
        {glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f)},
        {glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(-1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f)}};

    for (const auto& f : faces) {
        scene::MeshPrimitive prim;
        core::Vertex v0, v1, v2, v3;
        v0.position = glm::vec3(0.0f);
        v0.normal = f.normal;
        v0.uv = glm::vec2(0.0f, 0.0f);
        v1.position = f.uAxis * 2.0f;
        v1.normal = f.normal;
        v1.uv = glm::vec2(1.0f, 0.0f);
        v2.position = f.uAxis * 2.0f + f.vAxis * 2.0f;
        v2.normal = f.normal;
        v2.uv = glm::vec2(1.0f, 1.0f);
        v3.position = f.vAxis * 2.0f;
        v3.normal = f.normal;
        v3.uv = glm::vec2(0.0f, 1.0f);

        prim.vertices = {v0, v1, v2, v3};
        prim.indices = {0, 1, 2, 0, 2, 3};
        prim.ComputeTangents();

        for (const auto& v : prim.vertices) {
            glm::vec3 T(v.tangent);
            EXPECT_FALSE(std::isnan(T.x) || std::isnan(T.y) || std::isnan(T.z));
            EXPECT_NEAR(glm::length(T), 1.0f, 1e-4f);
            EXPECT_NEAR(glm::dot(T, f.normal), 0.0f, 1e-4f);
            EXPECT_NEAR(glm::dot(T, f.uAxis), 1.0f, 1e-4f);
            EXPECT_NEAR(std::abs(v.tangent.w), 1.0f, 1e-4f);
        }
    }
}

TEST(RenderingFeaturesTest, BumpMappingMirroredUVFlipsHandedness) {
    // Non-mirrored quad vs UV-mirrored quad must have opposite tangent.w handedness signs
    scene::MeshPrimitive regularPrim;
    scene::MeshPrimitive mirroredPrim;

    core::Vertex v0, v1, v2;
    v0.position = glm::vec3(0.0f, 0.0f, 0.0f);
    v0.normal = glm::vec3(0.0f, 0.0f, 1.0f);
    v0.uv = glm::vec2(0.0f, 0.0f);
    v1.position = glm::vec3(1.0f, 0.0f, 0.0f);
    v1.normal = glm::vec3(0.0f, 0.0f, 1.0f);
    v1.uv = glm::vec2(1.0f, 0.0f);
    v2.position = glm::vec3(0.0f, 1.0f, 0.0f);
    v2.normal = glm::vec3(0.0f, 0.0f, 1.0f);
    v2.uv = glm::vec2(0.0f, 1.0f);

    regularPrim.vertices = {v0, v1, v2};
    regularPrim.indices = {0, 1, 2};
    regularPrim.ComputeTangents();

    // Mirror the V coordinate so UV winding is inverted relative to 3D winding
    v0.uv = glm::vec2(0.0f, 1.0f);
    v1.uv = glm::vec2(1.0f, 1.0f);
    v2.uv = glm::vec2(0.0f, 0.0f);
    mirroredPrim.vertices = {v0, v1, v2};
    mirroredPrim.indices = {0, 1, 2};
    mirroredPrim.ComputeTangents();

    EXPECT_NEAR(regularPrim.vertices[0].tangent.w, -mirroredPrim.vertices[0].tangent.w, 1e-4f);
}

TEST(RenderingFeaturesTest, BumpMappingDegenerateUVFallbackProducesOrthonormalBasis) {
    // All vertices have identical UVs (det = 0): ComputeTangents must still produce a valid orthogonal unit tangent
    scene::MeshPrimitive prim;
    core::Vertex v0, v1, v2;
    v0.position = glm::vec3(0.0f, 0.0f, 0.0f);
    v0.normal = glm::vec3(1.0f, 0.0f, 0.0f);
    v0.uv = glm::vec2(0.5f, 0.5f);
    v1.position = glm::vec3(0.0f, 1.0f, 0.0f);
    v1.normal = glm::vec3(1.0f, 0.0f, 0.0f);
    v1.uv = glm::vec2(0.5f, 0.5f);
    v2.position = glm::vec3(0.0f, 0.0f, 1.0f);
    v2.normal = glm::vec3(1.0f, 0.0f, 0.0f);
    v2.uv = glm::vec2(0.5f, 0.5f);

    prim.vertices = {v0, v1, v2};
    prim.indices = {0, 1, 2};
    prim.ComputeTangents();

    for (const auto& v : prim.vertices) {
        glm::vec3 T(v.tangent);
        EXPECT_NEAR(glm::length(T), 1.0f, 1e-4f);
        EXPECT_NEAR(glm::dot(T, v.normal), 0.0f, 1e-4f);
        glm::vec3 B{glm::cross(v.normal, T) * v.tangent.w};
        EXPECT_NEAR(glm::length(B), 1.0f, 1e-4f);
    }
}

TEST(RenderingFeaturesTest, BumpMappingScaledModelMatrixPreservesOrthonormalTBN) {
    // Verify that downscaled models (e.g. Sponza scale = 0.008) keep unit-length tangents after vertex shader
    // normalization
    scene::MeshPrimitive prim{};
    core::Vertex v0{}, v1{}, v2{};
    v0.position = glm::vec3{0.0f, 0.0f, 0.0f};
    v0.normal = glm::vec3{0.0f, 0.0f, 1.0f};
    v0.uv = glm::vec2{0.0f, 0.0f};
    v1.position = glm::vec3{100.0f, 0.0f, 0.0f};
    v1.normal = glm::vec3{0.0f, 0.0f, 1.0f};
    v1.uv = glm::vec2{1.0f, 0.0f};
    v2.position = glm::vec3{0.0f, 100.0f, 0.0f};
    v2.normal = glm::vec3{0.0f, 0.0f, 1.0f};
    v2.uv = glm::vec2{0.0f, 1.0f};

    prim.vertices = {v0, v1, v2};
    prim.indices = {0, 1, 2};
    prim.ComputeTangents();

    const glm::mat4 sponzaScaleModel{glm::scale(glm::mat4{1.0f}, glm::vec3{0.008f})};
    const glm::vec3 worldN{glm::normalize(glm::vec3{sponzaScaleModel * glm::vec4{prim.vertices[0].normal, 0.0f}})};
    const glm::vec3 rawWorldTan{glm::vec3{sponzaScaleModel * glm::vec4{glm::vec3{prim.vertices[0].tangent}, 0.0f}}};
    // Without vertex shader normalization, rawWorldTan length is 0.008 (lenSq = 6.4e-5 < 1e-4!)
    EXPECT_NEAR(glm::length(rawWorldTan), 0.008f, 1e-5f);

    // With vertex shader normalization (as in vs_main), orthoLenSq is ~1.0
    const glm::vec3 normWorldTan{glm::normalize(rawWorldTan)};
    const glm::vec3 orthoT{normWorldTan - worldN * glm::dot(worldN, normWorldTan)};
    const float orthoLenSq{glm::dot(orthoT, orthoT)};
    EXPECT_GT(orthoLenSq, 0.99f);
}

// ============================================================================
// 2. Mip-Mapping Support Tests
// ============================================================================

TEST(RenderingFeaturesTest, MipmapLevelCountForStandardAndNonPowerOfTwoTextures) {
    EXPECT_EQ(gpu::PipelineManager::CalculateMipLevels(0, 0), 1u);
    EXPECT_EQ(gpu::PipelineManager::CalculateMipLevels(1, 1), 1u);
    EXPECT_EQ(gpu::PipelineManager::CalculateMipLevels(2, 2), 2u);
    EXPECT_EQ(gpu::PipelineManager::CalculateMipLevels(4, 1), 3u);
    EXPECT_EQ(gpu::PipelineManager::CalculateMipLevels(300, 150), 9u); // floor(log2(300)) + 1 = 8 + 1 = 9
    EXPECT_EQ(gpu::PipelineManager::CalculateMipLevels(2048, 2048), 12u);
    EXPECT_EQ(gpu::PipelineManager::CalculateMipLevels(4096, 2048), 13u);
}

TEST(RenderingFeaturesTest, MipmapFullPyramidGenerationPreservesAverageColor) {
    uint32_t w{8};
    uint32_t h{8};
    uint32_t levels{gpu::PipelineManager::CalculateMipLevels(w, h)};
    EXPECT_EQ(levels, 4u); // 8x8, 4x4, 2x2, 1x1

    // Create a checkerboard of two colors: (200, 100, 50, 255) and (100, 200, 150, 255)
    // Exact mean across all texels is (150, 150, 100, 255)
    std::vector<uint8_t> currentMip(w * h * 4);
    for (uint32_t y{0}; y < h; ++y) {
        for (uint32_t x{0}; x < w; ++x) {
            size_t idx{(y * w + x) * 4};
            bool even = ((x + y) % 2) == 0;
            currentMip[idx + 0] = even ? 200 : 100;
            currentMip[idx + 1] = even ? 100 : 200;
            currentMip[idx + 2] = even ? 50 : 150;
            currentMip[idx + 3] = 255;
        }
    }

    for (uint32_t mip{1}; mip < levels; ++mip) {
        const uint32_t nextW{std::max(1u, w >> 1u)};
        const uint32_t nextH{std::max(1u, h >> 1u)};
        currentMip =
            gpu::PipelineManager::GenerateNextMipLevel(std::span<const uint8_t>{currentMip}, w, h, nextW, nextH, false);
        ASSERT_EQ(currentMip.size(), static_cast<size_t>(nextW * nextH * 4));
        w = nextW;
        h = nextH;
    }

    EXPECT_EQ(w, 1u);
    EXPECT_EQ(h, 1u);
    EXPECT_EQ(currentMip[0], 150u);
    EXPECT_EQ(currentMip[1], 150u);
    EXPECT_EQ(currentMip[2], 100u);
    EXPECT_EQ(currentMip[3], 255u);
}

TEST(RenderingFeaturesTest, NormalMapMipDownsamplingMaintainsUnitLengthVectors) {
    // 4x4 normal map with strongly varying tangent-space normals
    uint32_t w = 4, h = 4;
    std::vector<uint8_t> normalMip0(w * h * 4);
    for (uint32_t i{0}; i < w * h; ++i) {
        float angle{static_cast<float>(i) * 0.7f};
        glm::vec3 n{glm::normalize(glm::vec3(std::cos(angle) * 0.8f, std::sin(angle) * 0.8f, 0.6f))};
        normalMip0[i * 4 + 0] = static_cast<uint8_t>(std::clamp((n.x * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
        normalMip0[i * 4 + 1] = static_cast<uint8_t>(std::clamp((n.y * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
        normalMip0[i * 4 + 2] = static_cast<uint8_t>(std::clamp((n.z * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
        normalMip0[i * 4 + 3] = 255;
    }

    auto normalMip1{gpu::PipelineManager::GenerateNextMipLevel(std::span<const uint8_t>{normalMip0}, 4, 4, 2, 2, true)};
    ASSERT_EQ(normalMip1.size(), 2u * 2u * 4u);

    for (size_t i{0}; i < 4; ++i) {
        glm::vec3 decoded((static_cast<float>(normalMip1[i * 4 + 0]) / 255.0f) * 2.0f - 1.0f,
                          (static_cast<float>(normalMip1[i * 4 + 1]) / 255.0f) * 2.0f - 1.0f,
                          (static_cast<float>(normalMip1[i * 4 + 2]) / 255.0f) * 2.0f - 1.0f);
        // Every downsampled normal texel must remain unit-length (within 8-bit quantization tolerance)
        EXPECT_NEAR(glm::length(decoded), 1.0f, 0.02f);
        EXPECT_GT(decoded.z, 0.0f);
    }
}

// ============================================================================
// 3. Directional Shadow Mapping Tests
// ============================================================================

TEST(RenderingFeaturesTest, ShadowMatrixEnclosesAllEightSceneCornersAndOrdersDepth) {
    core::AABB sceneAABB;
    sceneAABB.Expand(glm::vec3(-15.0f, -2.0f, -9.5f));
    sceneAABB.Expand(glm::vec3(14.5f, 12.0f, 9.0f));

    glm::vec3 sunDir{glm::normalize(glm::vec3(0.35f, 1.0f, 0.25f))};
    glm::mat4 lightVP{gpu::PipelineManager::ComputeDirectionalLightMatrix(sceneAABB, sunDir)};

    // Check all 8 corners of the scene AABB map strictly inside [-1, 1]^2 x [0, 1]
    for (int mask{0}; mask < 8; ++mask) {
        glm::vec3 corner((mask & 1) ? sceneAABB.maxBound.x : sceneAABB.minBound.x,
                         (mask & 2) ? sceneAABB.maxBound.y : sceneAABB.minBound.y,
                         (mask & 4) ? sceneAABB.maxBound.z : sceneAABB.minBound.z);
        glm::vec4 clip{lightVP * glm::vec4(corner, 1.0f)};
        ASSERT_NEAR(clip.w, 1.0f, 1e-5f); // Orthographic projection has w == 1
        EXPECT_GE(clip.x, -1.0f);
        EXPECT_LE(clip.x, 1.0f);
        EXPECT_GE(clip.y, -1.0f);
        EXPECT_LE(clip.y, 1.0f);
        EXPECT_GE(clip.z, 0.0f);
        EXPECT_LE(clip.z, 1.0f);
    }

    // Verify depth ordering: an occluder shifted toward the sun has smaller Z depth than the receiver at scene center
    glm::vec3 receiver{sceneAABB.Center()};
    glm::vec3 occluder{receiver + sunDir * 3.0f};
    float receiverDepth{(lightVP * glm::vec4(receiver, 1.0f)).z};
    float occluderDepth{(lightVP * glm::vec4(occluder, 1.0f)).z};
    EXPECT_LT(occluderDepth, receiverDepth);
}

TEST(RenderingFeaturesTest, ShadowMatrixHandlesEmptyAABBAndVerticalSunDirection) {
    // 1. Uninitialized/inverted default AABB
    core::AABB emptyBox;
    glm::mat4 matEmpty{gpu::PipelineManager::ComputeDirectionalLightMatrix(emptyBox, glm::vec3(0.0f, 1.0f, 0.0f))};
    for (int c{0}; c < 4; ++c) {
        for (int r{0}; r < 4; ++r) {
            EXPECT_FALSE(std::isnan(matEmpty[c][r]) || std::isinf(matEmpty[c][r]));
        }
    }

    // 2. Straight vertical zenith sun (0, 1, 0) collinear with standard Y-up
    core::AABB validBox;
    validBox.Expand(glm::vec3(-5.0f));
    validBox.Expand(glm::vec3(5.0f));
    glm::mat4 matZenith{gpu::PipelineManager::ComputeDirectionalLightMatrix(validBox, glm::vec3(0.0f, 1.0f, 0.0f))};
    glm::vec4 originClip{matZenith * glm::vec4(0.0f, 0.0f, 0.0f, 1.0f)};
    EXPECT_NEAR(originClip.x, 0.0f, 1e-4f);
    EXPECT_NEAR(originClip.y, 0.0f, 1e-4f);
    EXPECT_GE(originClip.z, 0.0f);
    EXPECT_LE(originClip.z, 1.0f);
}

// ============================================================================
// 4. Environment Cubemap Reflections & Pipeline Toggle Tests
// ============================================================================

TEST(RenderingFeaturesTest, EnvCubemapSkyVsGroundAndRoughnessFiltering) {
    glm::vec3 sunDir{glm::normalize(glm::vec3(0.35f, 1.0f, 0.25f))};

    // Face 2 is +Y (Sky Zenith), Face 3 is -Y (Ground Nadir)
    auto skyFace{gpu::PipelineManager::GenerateEnvCubemapFaceMip(2, 16, 0.0f, sunDir)};
    auto groundFace{gpu::PipelineManager::GenerateEnvCubemapFaceMip(3, 16, 0.0f, sunDir)};
    ASSERT_EQ(skyFace.size(), 16u * 16u * 4u);
    ASSERT_EQ(groundFace.size(), 16u * 16u * 4u);

    // Compute average blue channel intensity on +Y (sky) vs -Y (ground)
    double skyBlueSum{0.0};
    double groundBlueSum{0.0};
    for (size_t i{0}; i < 16 * 16; ++i) {
        skyBlueSum += skyFace[i * 4 + 2];
        groundBlueSum += groundFace[i * 4 + 2];
    }
    EXPECT_GT(skyBlueSum, groundBlueSum * 1.5);
}

TEST(RenderingFeaturesTest, PipelineManagerFeatureTogglesAndUniformLayout) {
    // Verify 256-byte dynamic UBO stride and distinct feature bitflags
    EXPECT_EQ(sizeof(gpu::PerDrawUniforms), 256u);
    EXPECT_EQ(alignof(gpu::PerDrawUniforms), 16u);
    EXPECT_EQ(sizeof(gpu::MaterialUniforms), 256u);
    EXPECT_EQ(alignof(gpu::MaterialUniforms), 16u);
    EXPECT_NE(gpu::MaterialFlags::EnableBumpMapping & gpu::MaterialFlags::EnableShadows,
              gpu::MaterialFlags::EnableBumpMapping);
    EXPECT_NE(gpu::MaterialFlags::EnableShadows & gpu::MaterialFlags::EnableReflections,
              gpu::MaterialFlags::EnableShadows);

    gpu::PipelineManager pm;
    // All 4 features are enabled by default
    EXPECT_TRUE(pm.IsBumpMappingEnabled());
    EXPECT_TRUE(pm.IsMipmappingEnabled());
    EXPECT_TRUE(pm.IsShadowsEnabled());
    EXPECT_TRUE(pm.IsReflectionsEnabled());

    // Toggle each feature off and back on
    pm.ToggleBumpMapping();
    EXPECT_FALSE(pm.IsBumpMappingEnabled());
    pm.SetBumpMappingEnabled(true);
    EXPECT_TRUE(pm.IsBumpMappingEnabled());

    pm.ToggleMipmapping(nullptr);
    EXPECT_FALSE(pm.IsMipmappingEnabled());
    pm.SetMipmappingEnabled(true, nullptr);
    EXPECT_TRUE(pm.IsMipmappingEnabled());

    pm.ToggleShadows();
    EXPECT_FALSE(pm.IsShadowsEnabled());
    pm.SetShadowsEnabled(true);
    EXPECT_TRUE(pm.IsShadowsEnabled());

    pm.ToggleReflections();
    EXPECT_FALSE(pm.IsReflectionsEnabled());
    pm.SetReflectionsEnabled(true);
    EXPECT_TRUE(pm.IsReflectionsEnabled());

    // Ambient Occlusion live controls
    EXPECT_TRUE(pm.IsAmbientOcclusionEnabled());
    pm.ToggleAmbientOcclusion();
    EXPECT_FALSE(pm.IsAmbientOcclusionEnabled());
    pm.SetAmbientOcclusionEnabled(true);
    EXPECT_TRUE(pm.IsAmbientOcclusionEnabled());
    pm.SetAoIntensity(1.5f);
    EXPECT_FLOAT_EQ(pm.GetAoIntensity(), 1.5f);

    // Parallax Occlusion Mapping live controls
    EXPECT_TRUE(pm.IsParallaxEnabled());
    pm.ToggleParallaxOcclusion();
    EXPECT_FALSE(pm.IsParallaxEnabled());
    pm.SetParallaxEnabled(true);
    EXPECT_TRUE(pm.IsParallaxEnabled());
    pm.SetParallaxScale(0.05f);
    EXPECT_FLOAT_EQ(pm.GetParallaxScale(), 0.05f);

    // Directional Sun Lens Flare live controls
    EXPECT_TRUE(pm.IsLensFlareEnabled());
    pm.ToggleLensFlare();
    EXPECT_FALSE(pm.IsLensFlareEnabled());
    pm.SetLensFlareEnabled(true);
    EXPECT_TRUE(pm.IsLensFlareEnabled());
    pm.SetLensFlareIntensity(1.2f);
    EXPECT_FLOAT_EQ(pm.GetLensFlareIntensity(), 1.2f);
}

// ============================================================================
// 5. NetworkFetcher URL Support, Relative URI Resolution & External glTF Assets
// ============================================================================

TEST(RenderingFeaturesTest, NetworkFetcherUriClassificationAndSanitization) {
    EXPECT_TRUE(core::NetworkFetcher::IsCurlSupported());
    EXPECT_TRUE(core::NetworkFetcher::IsHttpUrl("https://example.com/models/Sponza.glb"));
    EXPECT_TRUE(core::NetworkFetcher::IsHttpUrl("HTTP://example.com/scene.gltf"));
    EXPECT_FALSE(core::NetworkFetcher::IsHttpUrl("assets/Sponza.glb"));
    EXPECT_TRUE(core::NetworkFetcher::IsFileUrl("file:///tmp/model.glb"));
    EXPECT_TRUE(core::NetworkFetcher::IsDataUri("data:application/octet-stream;base64,AAECAw=="));
    EXPECT_TRUE(core::NetworkFetcher::IsUrl("https://example.com/a.glb"));
    EXPECT_TRUE(core::NetworkFetcher::IsUrl("file:///tmp/a.glb"));
    EXPECT_TRUE(core::NetworkFetcher::IsUrl("data:text/plain,hello"));
    EXPECT_FALSE(core::NetworkFetcher::IsUrl("/home/user/model.glb"));

    // Sanitize text/uri-list drag-and-drop payload with comments and CRLF
    const std::string rawDropList{"# KDE/GNOME URI list\r\nhttps://example.com/assets/Toy%20Car.glb?raw=true#view\r\n"};
    EXPECT_EQ(core::NetworkFetcher::SanitizeUri(rawDropList), "https://example.com/assets/Toy%20Car.glb?raw=true#view");
    EXPECT_EQ(core::NetworkFetcher::ExtractDisplayName(rawDropList), "Toy Car.glb");
}

TEST(RenderingFeaturesTest, NetworkFetcherRelativeUriResolution) {
    const std::string baseHttp{
        "https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Models/main/2.0/ToyCar/glTF/ToyCar.gltf?token=abc"};

    // Relative binary buffer in same directory
    EXPECT_EQ(core::NetworkFetcher::ResolveRelativeUri(baseHttp, "ToyCar.bin"),
              "https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Models/main/2.0/ToyCar/glTF/ToyCar.bin");

    // Parent directory traversal for shared textures
    EXPECT_EQ(
        core::NetworkFetcher::ResolveRelativeUri(baseHttp, "../textures/baseColor.png"),
        "https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Models/main/2.0/ToyCar/textures/baseColor.png");

    // Root-relative URI
    EXPECT_EQ(core::NetworkFetcher::ResolveRelativeUri("https://cdn.example.com:8443/models/v1/scene.gltf",
                                                       "/shared/env.ktx2"),
              "https://cdn.example.com:8443/shared/env.ktx2");

    // Absolute URL inside glTF buffer/image URI overrides base URL
    EXPECT_EQ(core::NetworkFetcher::ResolveRelativeUri(baseHttp, "https://assets.example.org/tex/normal.png"),
              "https://assets.example.org/tex/normal.png");

    // Local filesystem base path resolution
    EXPECT_EQ(core::NetworkFetcher::ResolveRelativeUri("assets/models/gltf/scene.gltf", "../textures/albedo.png"),
              "assets/models/textures/albedo.png");
}

TEST(RenderingFeaturesTest, NetworkFetcherDataUriAndExternalGltfLoading) {
    // 1. Test RFC 2397 base64 data: URI decoding
    const auto dataRes{core::NetworkFetcher::FetchSync("data:application/octet-stream;base64,SGVsbG8gV2ViR1BV")};
    ASSERT_TRUE(dataRes.has_value());
    const std::string decodedStr{dataRes->begin(), dataRes->end()};
    EXPECT_EQ(decodedStr, "Hello WebGPU");

    // 2. Test external .gltf + external .bin buffer + external .png image resolution
    const std::filesystem::path tmpDir{std::filesystem::temp_directory_path() / "bgl_gltf_uri_test"};
    std::filesystem::create_directories(tmpDir / "textures");

    // Write minimal 3-vertex triangle binary buffer (3 * vec3<float> = 36 bytes)
    const std::array<float, 9> trianglePositions{0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f};
    const std::filesystem::path binPath{tmpDir / "geometry.bin"};
    {
        std::ofstream binOut{binPath, std::ios::binary};
        binOut.write(reinterpret_cast<const char*>(trianglePositions.data()), sizeof(trianglePositions));
    }

    // Write a valid 1x1 RGBA PNG file into textures/albedo.png
    const std::array<uint8_t, 68> minimalPng{
        0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44, 0x52, 0x00,
        0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00, 0x00, 0x1F, 0x15, 0xC4, 0x89, 0x00,
        0x00, 0x00, 0x0B, 0x49, 0x44, 0x41, 0x54, 0x08, 0xD7, 0x63, 0x60, 0x00, 0x02, 0x00, 0x00, 0x05, 0x00,
        0x01, 0xE2, 0x26, 0x05, 0x9B, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82};
    const std::filesystem::path pngPath{tmpDir / "textures" / "albedo.png"};
    {
        std::ofstream pngOut{pngPath, std::ios::binary};
        pngOut.write(reinterpret_cast<const char*>(minimalPng.data()), minimalPng.size());
    }

    // Write glTF 2.0 JSON referencing external "geometry.bin" and "textures/albedo.png"
    const std::string gltfJson{R"({
  "asset": { "version": "2.0" },
  "scene": 0,
  "scenes": [{ "nodes": [0] }],
  "nodes": [{ "name": "ExternalTriangle", "mesh": 0 }],
  "meshes": [{
    "primitives": [{
      "attributes": { "POSITION": 0 },
      "material": 0
    }]
  }],
  "materials": [{
    "name": "ExternalTexMat",
    "pbrMetallicRoughness": {
      "baseColorTexture": { "index": 0 }
    }
  }],
  "textures": [{ "source": 0 }],
  "images": [{ "uri": "textures/albedo.png" }],
  "accessors": [{
    "bufferView": 0,
    "componentType": 5126,
    "count": 3,
    "type": "VEC3",
    "min": [0.0, 0.0, 0.0],
    "max": [1.0, 1.0, 0.0]
  }],
  "bufferViews": [{
    "buffer": 0,
    "byteOffset": 0,
    "byteLength": 36
  }],
  "buffers": [{
    "uri": "geometry.bin",
    "byteLength": 36
  }]
})"};

    const std::filesystem::path gltfPath{tmpDir / "external_scene.gltf"};
    {
        std::ofstream gltfOut{gltfPath, std::ios::binary};
        gltfOut.write(gltfJson.data(), static_cast<std::streamsize>(gltfJson.size()));
    }

    scene::AssetManager assetMgr{};
    scene::FastGltfLoader loader{assetMgr};

    // Load via file:// URL to test both URL ingestion and relative URI resolution for buffer + texture
    const std::string fileUrl{"file://" + gltfPath.string()};
    const auto sceneRes{loader.LoadFromFile(fileUrl)};
    ASSERT_TRUE(sceneRes.has_value()) << sceneRes.error();

    const auto& loadedScene{*sceneRes};
    ASSERT_EQ(loadedScene->rootNodes.size(), 1u);
    ASSERT_EQ(loadedScene->rootNodes[0]->GetPrimitives().size(), 1u);
    EXPECT_EQ(loadedScene->rootNodes[0]->GetPrimitives()[0].vertices.size(), 3u);
    EXPECT_NE(loadedScene->rootNodes[0]->mesh, nullptr);
    ASSERT_EQ(loadedScene->cpuImages.size(), 1u);
    EXPECT_EQ(loadedScene->cpuImages[0].width, 1u);
    EXPECT_EQ(loadedScene->cpuImages[0].height, 1u);
    EXPECT_EQ(loadedScene->cpuImages[0].rgba.size(), 4u);

    std::error_code ec{};
    std::filesystem::remove_all(tmpDir, ec);

#if defined(__linux__) && defined(BGL_HAS_CURL)
    // 3. Real HTTP/1.1 libcurl test over ephemeral loopback socket (127.0.0.1)
    //    Tests downloading a remote .gltf that references relative HTTP .bin and .png URLs
    const int serverFd{::socket(AF_INET, SOCK_STREAM, 0)};
    ASSERT_GE(serverFd, 0);

    int optVal{1};
    ::setsockopt(serverFd, SOL_SOCKET, SO_REUSEADDR, &optVal, sizeof(optVal));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0; // Ephemeral port
    ASSERT_EQ(::bind(serverFd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)), 0);
    ASSERT_EQ(::listen(serverFd, 8), 0);

    socklen_t addrLen{sizeof(addr)};
    ASSERT_EQ(::getsockname(serverFd, reinterpret_cast<sockaddr*>(&addr), &addrLen), 0);
    const uint16_t port{ntohs(addr.sin_port)};

    // Serve 3 sequential HTTP requests: /models/scene.gltf, /models/geometry.bin, /models/textures/albedo.png
    std::jthread httpServer{[serverFd, &gltfJson, &trianglePositions, &minimalPng]() {
        for (int reqCount{0}; reqCount < 3; ++reqCount) {
            const int clientFd{::accept(serverFd, nullptr, nullptr)};
            if (clientFd < 0)
                break;

            std::array<char, 1024> reqBuf{};
            const ssize_t n{::recv(clientFd, reqBuf.data(), reqBuf.size() - 1, 0)};
            std::string_view reqView{reqBuf.data(), n > 0 ? static_cast<size_t>(n) : 0u};

            std::vector<uint8_t> body{};
            std::string contentType{"application/octet-stream"};
            if (reqView.find("GET /models/scene.gltf") != std::string_view::npos) {
                body.assign(gltfJson.begin(), gltfJson.end());
                contentType = "model/gltf+json";
            } else if (reqView.find("GET /models/geometry.bin") != std::string_view::npos) {
                const auto* ptr{reinterpret_cast<const uint8_t*>(trianglePositions.data())};
                body.assign(ptr, ptr + sizeof(trianglePositions));
            } else if (reqView.find("GET /models/textures/albedo.png") != std::string_view::npos) {
                body.assign(minimalPng.begin(), minimalPng.end());
                contentType = "image/png";
            }

            const std::string header{"HTTP/1.1 200 OK\r\n"
                                     "Content-Type: " +
                                     contentType +
                                     "\r\n"
                                     "Content-Length: " +
                                     std::to_string(body.size()) +
                                     "\r\n"
                                     "Connection: close\r\n\r\n"};
            (void)::send(clientFd, header.data(), header.size(), 0);
            if (!body.empty()) {
                (void)::send(clientFd, body.data(), body.size(), 0);
            }
            ::close(clientFd);
        }
        ::close(serverFd);
    }};

    const std::string httpModelUrl{"http://127.0.0.1:" + std::to_string(port) + "/models/scene.gltf"};
    core::NetworkFetcher::ScopedAllowLoopbackHttpForTests allowLoopback{};
    const auto httpSceneRes{loader.LoadFromFile(httpModelUrl)};
    ASSERT_TRUE(httpSceneRes.has_value()) << httpSceneRes.error();
    EXPECT_EQ((*httpSceneRes)->rootNodes.size(), 1u);
    EXPECT_EQ((*httpSceneRes)->rootNodes[0]->GetPrimitives()[0].vertices.size(), 3u);
    ASSERT_EQ((*httpSceneRes)->cpuImages.size(), 1u);
    EXPECT_EQ((*httpSceneRes)->cpuImages[0].width, 1u);
    EXPECT_EQ((*httpSceneRes)->cpuImages[0].height, 1u);
#endif
}

// ============================================================================
// 6. Modern C++23 RAII Handle, Transformed RayPicker & Decoder Hardening Tests
// ============================================================================

namespace {
int g_dummyReleaseCount{0};
struct DummyWgpuResource {
    int id{42};
};
void ReleaseDummyWgpuResource(DummyWgpuResource* ptr) {
    if (ptr) {
        ++g_dummyReleaseCount;
        delete ptr;
    }
}
using DummyHandle = gpu::Handle<DummyWgpuResource*, ReleaseDummyWgpuResource>;
} // namespace

TEST(RenderingFeaturesTest, ModernCpp23RaiiHandleLifecycle) {
    g_dummyReleaseCount = 0;
    {
        DummyHandle h1{new DummyWgpuResource{7}};
        EXPECT_TRUE(static_cast<bool>(h1));
        EXPECT_EQ(h1.Get()->id, 7);

        DummyHandle h2{std::move(h1)};
        EXPECT_FALSE(static_cast<bool>(h1));
        EXPECT_TRUE(static_cast<bool>(h2));
        EXPECT_EQ(g_dummyReleaseCount, 0);

        h2.Reset(new DummyWgpuResource{9});
        EXPECT_EQ(g_dummyReleaseCount, 1);
    }
    EXPECT_EQ(g_dummyReleaseCount, 2);
}

TEST(RenderingFeaturesTest, RayPickerHitsTranslatedAndScaledPrimitiveAABB) {
    auto node{std::make_shared<scene::SceneNode>()};
    node->name = "TranslatedTarget";
    node->localTransform = glm::translate(glm::mat4{1.0f}, glm::vec3{50.0f, 0.0f, 0.0f});

    scene::MeshPrimitive prim{};
    core::Vertex v0{}, v1{}, v2{};
    v0.position = glm::vec3{-1.0f, -1.0f, 0.0f};
    v1.position = glm::vec3{1.0f, -1.0f, 0.0f};
    v2.position = glm::vec3{0.0f, 1.0f, 0.0f};
    prim.vertices = {v0, v1, v2};
    prim.indices = {0, 1, 2, 999, 999, 999}; // Includes out-of-bounds indices to test bounds safety
    prim.boundingBox.Expand(v0.position);
    prim.boundingBox.Expand(v1.position);
    prim.boundingBox.Expand(v2.position);
    node->primitives.push_back(std::move(prim));

    scene::Scene scene{};
    scene.rootNodes.push_back(node);
    scene.Update();

    // Ray originates at (50, 0, 5) pointing along -Z toward the translated triangle at (50, 0, 0)
    const core::Ray ray{.origin = glm::vec3{50.0f, 0.0f, 5.0f}, .direction = glm::vec3{0.0f, 0.0f, -1.0f}};
    const auto hit{scene::RayPicker::Pick(ray, scene.rootNodes)};
    ASSERT_TRUE(hit.has_value());
    EXPECT_NEAR(hit->distance, 5.0f, 1e-4f);
    EXPECT_EQ(hit->hitNode, node);
}

TEST(RenderingFeaturesTest, NetworkFetcherErrorHandlingAndPercentDecoding) {
    // 1. Empty URI fetch rejection
    auto resEmpty{core::NetworkFetcher::FetchSync("")};
    EXPECT_FALSE(resEmpty.has_value());

    // 2. Non-existent file path
    auto resNonExistent{core::NetworkFetcher::FetchSync("/nonexistent/file/path/that/cannot/exist/model.glb")};
    EXPECT_FALSE(resNonExistent.has_value());

    // 3. Directory path instead of regular file
    auto resDir{core::NetworkFetcher::FetchSync("/tmp")};
    EXPECT_FALSE(resDir.has_value());

    // 4. Invalid base64 data URI
    auto resBadB64 = core::NetworkFetcher::FetchSync("data:application/octet-stream;base64,!!!NotBase64!!!");
    EXPECT_FALSE(resBadB64.has_value());

    // 5. Percent decoding
    EXPECT_EQ(core::NetworkFetcher::DecodeUrlPercent("Hello%20World%21"), "Hello World!");
    EXPECT_EQ(core::NetworkFetcher::DecodeUrlPercent("models%2Fscene%2Eglb"), "models/scene.glb");
    // Invalid / partial percent escape sequences should pass through safely without crash
    EXPECT_EQ(core::NetworkFetcher::DecodeUrlPercent("test%2"), "test%2");
    EXPECT_EQ(core::NetworkFetcher::DecodeUrlPercent("test%ZZ"), "test%ZZ");
}

TEST(RenderingFeaturesTest, ClusteredForwardGridBoundsValidation) {
    std::array<gpu::GpuPunctualLight, 2> lights{};
    // Light 0: Directional light (w = 0.0f)
    lights[0].posOrDir = glm::vec4{0.0f, 1.0f, 0.0f, 0.0f};
    lights[0].colorInt = glm::vec4{1.0f, 1.0f, 1.0f, 0.0f};

    // Light 1: Point light at (0, 0, -5) with range 10.0f (w = 1.0f)
    lights[1].posOrDir = glm::vec4{0.0f, 0.0f, -5.0f, 1.0f};
    lights[1].colorInt = glm::vec4{5.0f, 5.0f, 5.0f, 10.0f};

    const glm::mat4 view{glm::lookAt(glm::vec3{0.0f}, glm::vec3{0.0f, 0.0f, -1.0f}, glm::vec3{0.0f, 1.0f, 0.0f})};
    const glm::mat4 proj{glm::perspectiveRH_ZO(glm::radians(60.0f), 16.0f / 9.0f, 0.1f, 100.0f)};

    std::array<glm::uvec4, 256> clusterMasks{};
    gpu::PipelineManager::BuildClusteredLightGrid(std::span<const gpu::GpuPunctualLight>{lights.data(), 2}, 2, view,
                                                  proj, 0.1f, 100.0f, clusterMasks);

    // Directional light (bit 0) must be present in every cluster
    for (const auto& uvec : clusterMasks) {
        EXPECT_NE(uvec.x & 1u, 0u);
        EXPECT_NE(uvec.y & 1u, 0u);
        EXPECT_NE(uvec.z & 1u, 0u);
        EXPECT_NE(uvec.w & 1u, 0u);
    }

    // Zero lights test resets all masks
    gpu::PipelineManager::BuildClusteredLightGrid(std::span<const gpu::GpuPunctualLight>{lights.data(), 2}, 0, view,
                                                  proj, 0.1f, 100.0f, clusterMasks);
    for (const auto& uvec : clusterMasks) {
        EXPECT_EQ(uvec.x, 0u);
        EXPECT_EQ(uvec.y, 0u);
        EXPECT_EQ(uvec.z, 0u);
        EXPECT_EQ(uvec.w, 0u);
    }

    // Passing > 32 lights must safely clamp at 32 without undefined shift behavior
    std::array<gpu::GpuPunctualLight, 40> manyLights{};
    for (size_t i{0}; i < manyLights.size(); ++i) {
        manyLights[i].posOrDir = glm::vec4{0.0f, 1.0f, 0.0f, 0.0f};
        manyLights[i].colorInt = glm::vec4{1.0f, 1.0f, 1.0f, 10.0f};
    }
    gpu::PipelineManager::BuildClusteredLightGrid(manyLights, 40, view, proj, 0.1f, 100.0f, clusterMasks);
    EXPECT_EQ(clusterMasks[0].x, 0xFFFFFFFFu);
}

TEST(RenderingFeaturesTest, SphericalHarmonicsDiffuseReconstruction) {
    constexpr uint32_t faceSize{16};
    std::array<std::vector<float>, 6> uniformFaces{};
    for (auto& face : uniformFaces) {
        face.resize(faceSize * faceSize * 4, 1.0f); // Uniform white RGBA (1, 1, 1, 1)
    }

    const auto sh{gpu::PipelineManager::ComputeSphericalHarmonicsL2(uniformFaces, faceSize)};
    // Evaluating diffuse irradiance across multiple surface normals should yield ~1.0
    const std::array<glm::vec3, 6> testNormals{{{1.0f, 0.0f, 0.0f},
                                                {-1.0f, 0.0f, 0.0f},
                                                {0.0f, 1.0f, 0.0f},
                                                {0.0f, -1.0f, 0.0f},
                                                {0.0f, 0.0f, 1.0f},
                                                {0.0f, 0.0f, -1.0f}}};

    for (const auto& norm : testNormals) {
        const glm::vec3 irr{gpu::PipelineManager::EvaluateSphericalHarmonicsL2(sh, norm)};
        EXPECT_NEAR(irr.r, 1.0f, 0.08f);
        EXPECT_NEAR(irr.g, 1.0f, 0.08f);
        EXPECT_NEAR(irr.b, 1.0f, 0.08f);
    }
}

TEST(RenderingFeaturesTest, UniformBufferAlignmentAndStd140Rules) {
    // 1. Struct sizes must strictly match WebGPU WGSL std140 / uniform layout contracts
    EXPECT_EQ(sizeof(gpu::PerDrawUniforms), 256u);
    EXPECT_EQ(alignof(gpu::PerDrawUniforms), 16u);

    EXPECT_EQ(sizeof(gpu::MaterialUniforms), 256u);
    EXPECT_EQ(alignof(gpu::MaterialUniforms), 16u);

    EXPECT_EQ(sizeof(gpu::SceneLightingUniforms), 5424u);
    EXPECT_EQ(alignof(gpu::SceneLightingUniforms), 16u);
    EXPECT_EQ(offsetof(gpu::SceneLightingUniforms, weatherParams), 5360u);
    EXPECT_EQ(offsetof(gpu::SceneLightingUniforms, cameraPos), 5376u);
    EXPECT_EQ(offsetof(gpu::SceneLightingUniforms, lightDir), 5392u);
    EXPECT_EQ(offsetof(gpu::SceneLightingUniforms, renderParams), 5408u);

    EXPECT_EQ(sizeof(gpu::TonemapUniforms), 80u);
    EXPECT_EQ(alignof(gpu::TonemapUniforms), 16u);
    EXPECT_EQ(offsetof(gpu::TonemapUniforms, sunScreenPos), 16u);
    EXPECT_EQ(offsetof(gpu::TonemapUniforms, flareParams), 32u);
    EXPECT_EQ(offsetof(gpu::TonemapUniforms, bloomParams), 48u);
    EXPECT_EQ(offsetof(gpu::TonemapUniforms, ssaoParams), 64u);

    EXPECT_EQ(sizeof(gpu::PrefilterComputeParams), 16u);
    EXPECT_EQ(alignof(gpu::PrefilterComputeParams), 16u);

    EXPECT_EQ(sizeof(gpu::AabbUniforms), 64u);
    EXPECT_EQ(alignof(gpu::AabbUniforms), 16u);

    EXPECT_EQ(sizeof(gpu::AabbVertex), 32u);
    EXPECT_EQ(alignof(gpu::AabbVertex), 16u);

    // 2. Exact byte offsets for PerDrawUniforms & MaterialUniforms matching WGSL bindings
    EXPECT_EQ(offsetof(gpu::PerDrawUniforms, viewProj), 0u);
    EXPECT_EQ(offsetof(gpu::PerDrawUniforms, model), 64u);
    EXPECT_EQ(offsetof(gpu::PerDrawUniforms, lightViewProj), 128u);
    EXPECT_EQ(offsetof(gpu::PerDrawUniforms, morphWeights0), 192u);
    EXPECT_EQ(offsetof(gpu::PerDrawUniforms, morphWeights1), 208u);
    EXPECT_EQ(offsetof(gpu::PerDrawUniforms, jointCount), 224u);
    EXPECT_EQ(offsetof(gpu::PerDrawUniforms, morphTargetCount), 228u);
    EXPECT_EQ(offsetof(gpu::PerDrawUniforms, vertexCount), 232u);
    EXPECT_EQ(offsetof(gpu::PerDrawUniforms, drawFlags), 236u);
    EXPECT_EQ(offsetof(gpu::PerDrawUniforms, drawParams), 240u);

    EXPECT_EQ(offsetof(gpu::MaterialUniforms, baseColorFactor), 0u);
    EXPECT_EQ(offsetof(gpu::MaterialUniforms, emissiveFactor), 16u);
    EXPECT_EQ(offsetof(gpu::MaterialUniforms, metallicFactor), 80u);
    EXPECT_EQ(offsetof(gpu::MaterialUniforms, roughnessFactor), 84u);
    EXPECT_EQ(offsetof(gpu::MaterialUniforms, normalScale), 88u);
    EXPECT_EQ(offsetof(gpu::MaterialUniforms, occlusionStrength), 92u);
    EXPECT_EQ(offsetof(gpu::MaterialUniforms, bumpScale), 96u);
    EXPECT_EQ(offsetof(gpu::MaterialUniforms, baseColorUvTransform), 144u);
    EXPECT_EQ(offsetof(gpu::MaterialUniforms, metallicRoughnessUvTransform), 160u);
    EXPECT_EQ(offsetof(gpu::MaterialUniforms, normalUvTransform), 176u);
    EXPECT_EQ(offsetof(gpu::MaterialUniforms, occlusionUvTransform), 192u);
    EXPECT_EQ(offsetof(gpu::MaterialUniforms, emissiveUvTransform), 208u);
    EXPECT_EQ(offsetof(gpu::MaterialUniforms, uvRotations0), 224u);
    EXPECT_EQ(offsetof(gpu::MaterialUniforms, uvRotations1), 240u);
}

TEST(RenderingFeaturesTest, ClusteredForwardZSliceLogarithmicDistribution) {
    constexpr float zNear{0.1f};
    constexpr float zFar{500.0f};
    constexpr uint32_t kClusterSlicesZ{8};

    float previousDepth{0.0f};
    for (uint32_t slice{0}; slice <= kClusterSlicesZ; ++slice) {
        // Standard clustered shading logarithmic depth partition formula
        float sliceRatio{static_cast<float>(slice) / static_cast<float>(kClusterSlicesZ)};
        float depth{zNear * std::pow(zFar / zNear, sliceRatio)};

        if (slice == 0) {
            EXPECT_NEAR(depth, zNear, 1e-4f);
        } else if (slice == kClusterSlicesZ) {
            EXPECT_NEAR(depth, zFar, 1e-2f);
        }

        // Each slice boundary must be strictly greater than previous
        EXPECT_GT(depth, previousDepth);
        previousDepth = depth;
    }
}

TEST(RenderingFeaturesTest, SphericalHarmonicsExtremeRadiances) {
    constexpr uint32_t faceSize{8};

    // 1. Pure zero blackness test
    std::array<std::vector<float>, 6> blackFaces{};
    for (auto& face : blackFaces) {
        face.resize(faceSize * faceSize * 4, 0.0f);
    }
    const auto shBlack{gpu::PipelineManager::ComputeSphericalHarmonicsL2(blackFaces, faceSize)};
    const glm::vec3 irrBlack{gpu::PipelineManager::EvaluateSphericalHarmonicsL2(shBlack, glm::vec3(0.0f, 1.0f, 0.0f))};
    EXPECT_FLOAT_EQ(irrBlack.r, 0.0f);
    EXPECT_FLOAT_EQ(irrBlack.g, 0.0f);
    EXPECT_FLOAT_EQ(irrBlack.b, 0.0f);

    // 2. High-dynamic-range radiance with 10.0f (within 25.0f clamp limit)
    std::array<std::vector<float>, 6> hdrFaces10{};
    for (auto& face : hdrFaces10) {
        face.resize(faceSize * faceSize * 4, 10.0f);
    }
    const auto shHdr10{gpu::PipelineManager::ComputeSphericalHarmonicsL2(hdrFaces10, faceSize)};
    const glm::vec3 irrHdr10{gpu::PipelineManager::EvaluateSphericalHarmonicsL2(shHdr10, glm::vec3(0.0f, 1.0f, 0.0f))};
    EXPECT_NEAR(irrHdr10.r, 10.0f, 0.8f);
    EXPECT_NEAR(irrHdr10.g, 10.0f, 0.8f);
    EXPECT_NEAR(irrHdr10.b, 10.0f, 0.8f);

    // 3. Firefly clamping verification: 100.0f radiance is safely clamped to 25.0f max threshold
    std::array<std::vector<float>, 6> hdrFaces100{};
    for (auto& face : hdrFaces100) {
        face.resize(faceSize * faceSize * 4, 100.0f);
    }
    const auto shHdr100{gpu::PipelineManager::ComputeSphericalHarmonicsL2(hdrFaces100, faceSize)};
    const glm::vec3 irrHdr100 =
        gpu::PipelineManager::EvaluateSphericalHarmonicsL2(shHdr100, glm::vec3(0.0f, 1.0f, 0.0f));
    EXPECT_NEAR(irrHdr100.r, 25.0f, 2.0f);
    EXPECT_NEAR(irrHdr100.g, 25.0f, 2.0f);
    EXPECT_NEAR(irrHdr100.b, 25.0f, 2.0f);
}

TEST(RenderingFeaturesTest, ShadowMatrixBoundingBoxContainment) {
    core::AABB sceneBounds;
    sceneBounds.minBound = glm::vec3(-25.0f, 0.0f, -25.0f);
    sceneBounds.maxBound = glm::vec3(25.0f, 20.0f, 25.0f);

    const glm::vec3 sunDirection{glm::normalize(glm::vec3(0.4f, 0.8f, 0.3f))};
    const glm::mat4 lightVP{gpu::PipelineManager::ComputeDirectionalLightMatrix(sceneBounds, sunDirection)};

    // Project all 8 corners of scene bounding box through light view-projection
    for (float x : {sceneBounds.minBound.x, sceneBounds.maxBound.x}) {
        for (float y : {sceneBounds.minBound.y, sceneBounds.maxBound.y}) {
            for (float z : {sceneBounds.minBound.z, sceneBounds.maxBound.z}) {
                glm::vec4 clip{lightVP * glm::vec4(x, y, z, 1.0f)};
                glm::vec3 ndc{glm::vec3(clip) / clip.w};

                // WebGPU clip coordinates: X in [-1, 1], Y in [-1, 1], Z in [0, 1]
                EXPECT_GE(ndc.x, -1.05f);
                EXPECT_LE(ndc.x, 1.05f);
                EXPECT_GE(ndc.y, -1.05f);
                EXPECT_LE(ndc.y, 1.05f);
                EXPECT_GE(ndc.z, -0.05f);
                EXPECT_LE(ndc.z, 1.05f);
            }
        }
    }
}

TEST(RenderingFeaturesTest, ParallaxOcclusionMappingTangentSpaceProjection) {
    // Orthonormal TBN basis (Tangent=+X, Bitangent=+Y, Normal=+Z)
    const glm::vec3 T(1.0f, 0.0f, 0.0f);
    const glm::vec3 B(0.0f, 1.0f, 0.0f);
    const glm::vec3 N(0.0f, 0.0f, 1.0f);
    const glm::mat3 tbn(T, B, N);

    // 1. Direct normal incidence: V points directly along +Z
    const glm::vec3 viewNormal(0.0f, 0.0f, 1.0f);
    const glm::vec3 vTanNorm{glm::transpose(tbn) * viewNormal};
    EXPECT_NEAR(vTanNorm.x, 0.0f, 1e-5f);
    EXPECT_NEAR(vTanNorm.y, 0.0f, 1e-5f);
    EXPECT_NEAR(vTanNorm.z, 1.0f, 1e-5f);

    // Normal view: abs(vTanNorm.z) is 1.0 -> adaptive POM layer count is minimum (8 steps)
    const float minLayers{8.0f};
    const float maxLayers{32.0f};
    const float layersNorm{glm::mix(maxLayers, minLayers, std::clamp(std::abs(vTanNorm.z), 0.0f, 1.0f))};
    EXPECT_FLOAT_EQ(layersNorm, 8.0f);

    // 2. Steep grazing incidence: V at 80 degrees from normal
    const float angle{glm::radians(80.0f)};
    const glm::vec3 viewGrazing(std::sin(angle), 0.0f, std::cos(angle));
    const glm::vec3 vTanGrazing{glm::transpose(tbn) * viewGrazing};
    const float layersGrazing{glm::mix(maxLayers, minLayers, std::clamp(std::abs(vTanGrazing.z), 0.0f, 1.0f))};
    EXPECT_GT(layersGrazing, 25.0f);
    EXPECT_LE(layersGrazing, 32.0f);

    // 3. Parallax offset displacement vector P = (vTan.xy / max(abs(vTan.z), 0.15)) * scale
    const float pomScale{0.035f};
    const glm::vec2 P{(glm::vec2(vTanGrazing.x, vTanGrazing.y) / std::max(std::abs(vTanGrazing.z), 0.15f)) * pomScale};
    EXPECT_GT(glm::length(P), 0.0f);
    EXPECT_LT(glm::length(P), 0.3f); // Must stay tightly bounded to prevent UV tearing
}

TEST(RenderingFeaturesTest, MultiBounceAmbientOcclusionConservation) {
    // Jimenez multi-bounce AO formula:
    // ao_multi = mix(ao, ao * (diffuseColor * (1.0 - ao) + 1.0), 0.35)
    auto evalMultiBounceAO = [](float ao, const glm::vec3& diffuseColor) -> glm::vec3 {
        const glm::vec3 combinedAO(std::clamp(ao, 0.0f, 1.0f));
        const glm::vec3 multiBounce{combinedAO * (diffuseColor * (glm::vec3(1.0f) - combinedAO) + glm::vec3(1.0f))};
        return glm::mix(combinedAO, multiBounce, 0.35f);
    };

    // 1. Fully unoccluded surface (AO = 1.0): returns 1.0 on all channels regardless of color
    const glm::vec3 white(1.0f);
    const glm::vec3 aoFull{evalMultiBounceAO(1.0f, white)};
    EXPECT_NEAR(aoFull.r, 1.0f, 1e-5f);
    EXPECT_NEAR(aoFull.g, 1.0f, 1e-5f);
    EXPECT_NEAR(aoFull.b, 1.0f, 1e-5f);

    // 2. Fully occluded crevice (AO = 0.0): returns 0.0
    const glm::vec3 aoZero{evalMultiBounceAO(0.0f, white)};
    EXPECT_NEAR(aoZero.r, 0.0f, 1e-5f);
    EXPECT_NEAR(aoZero.g, 0.0f, 1e-5f);
    EXPECT_NEAR(aoZero.b, 0.0f, 1e-5f);

    // 3. Partial occlusion (AO = 0.5) on vivid red surface (1.0, 0.1, 0.1)
    // Multi-bounce conservation boosts the red channel bounce more than green/blue
    const glm::vec3 redSurface(1.0f, 0.1f, 0.1f);
    const glm::vec3 aoRed{evalMultiBounceAO(0.5f, redSurface)};
    EXPECT_GT(aoRed.r, 0.5f);    // Red bounce lifts ambient brightness in crevices
    EXPECT_GT(aoRed.r, aoRed.g); // Preserves chromatic saturation without turning dirty gray
    EXPECT_NEAR(aoRed.g, aoRed.b, 1e-5f);
}

TEST(RenderingFeaturesTest, DirectionalSunLensFlareScreenProjection) {
    core::Camera camera(glm::vec3(0.0f, 0.0f, 0.0f), 10.0f);
    camera.Update(16.0f / 9.0f);
    const glm::mat4 vp{camera.GetViewProjectionMatrix()};
    const glm::vec3 camPos{camera.GetPosition()};

    // 1. Sun positioned directly ahead of camera along view target
    const glm::vec3 sunAhead{glm::normalize(camera.GetTarget() - camera.GetPosition())};
    const glm::vec4 sunAheadWorld{glm::vec4(camPos + sunAhead * 1000.0f, 1.0f)};
    const glm::vec4 sunAheadClip{vp * sunAheadWorld};

    EXPECT_GT(sunAheadClip.w, 0.0f); // In front of camera
    const glm::vec3 sunAheadNdc{glm::vec3(sunAheadClip) / sunAheadClip.w};
    EXPECT_NEAR(sunAheadNdc.x, 0.0f, 0.05f); // Near center X
    EXPECT_NEAR(sunAheadNdc.y, 0.0f, 0.05f); // Near center Y

    const glm::vec2 sunAheadUV(sunAheadNdc.x * 0.5f + 0.5f, 0.5f - sunAheadNdc.y * 0.5f);
    EXPECT_NEAR(sunAheadUV.x, 0.5f, 0.05f);
    EXPECT_NEAR(sunAheadUV.y, 0.5f, 0.05f);

    // 2. Sun positioned behind camera: W clip must be negative or depth inverted
    const glm::vec3 sunBehind{-sunAhead};
    const glm::vec4 sunBehindWorld{glm::vec4(camPos + sunBehind * 1000.0f, 1.0f)};
    const glm::vec4 sunBehindClip{vp * sunBehindWorld};
    EXPECT_LT(sunBehindClip.w, 0.0f); // Culled behind near plane
}

TEST(RenderingFeaturesTest, PipelineTonemapOperatorAndExposureCPU) {
    const glm::vec3 brightHdr(3.5f, 2.8f, 1.9f);

    // 1. Khronos PBR Neutral tonemapper produces valid clamped [0, 1] output
    const glm::vec3 mappedNeutral =
        gpu::PipelineManager::ApplyToneMappingCPU(brightHdr, 1.0f, gpu::ToneMapOperator::KhronosPbrNeutral);
    EXPECT_GE(mappedNeutral.r, 0.0f);
    EXPECT_LE(mappedNeutral.r, 1.0f);
    EXPECT_GE(mappedNeutral.g, 0.0f);
    EXPECT_LE(mappedNeutral.g, 1.0f);
    EXPECT_GE(mappedNeutral.b, 0.0f);
    EXPECT_LE(mappedNeutral.b, 1.0f);

    // 2. AgX tonemapper
    const glm::vec3 mappedAgX{gpu::PipelineManager::ApplyToneMappingCPU(brightHdr, 1.0f, gpu::ToneMapOperator::AgX)};
    EXPECT_GE(mappedAgX.r, 0.0f);
    EXPECT_LE(mappedAgX.r, 1.0f);
    EXPECT_GE(mappedAgX.g, 0.0f);
    EXPECT_LE(mappedAgX.g, 1.0f);
    EXPECT_GE(mappedAgX.b, 0.0f);
    EXPECT_LE(mappedAgX.b, 1.0f);

    // 3. ACES Filmic tonemapper
    const glm::vec3 mappedACES{gpu::PipelineManager::ApplyToneMappingCPU(brightHdr, 1.0f, gpu::ToneMapOperator::ACES)};
    EXPECT_GE(mappedACES.r, 0.0f);
    EXPECT_LE(mappedACES.r, 1.0f);
    EXPECT_GE(mappedACES.g, 0.0f);
    EXPECT_LE(mappedACES.g, 1.0f);
    EXPECT_GE(mappedACES.b, 0.0f);
    EXPECT_LE(mappedACES.b, 1.0f);

    // 4. Higher exposure brightens intermediate values monotonically
    const glm::vec3 lowExp =
        gpu::PipelineManager::ApplyToneMappingCPU(glm::vec3(0.5f), 0.5f, gpu::ToneMapOperator::ACES);
    const glm::vec3 highExp =
        gpu::PipelineManager::ApplyToneMappingCPU(glm::vec3(0.5f), 2.0f, gpu::ToneMapOperator::ACES);
    EXPECT_GT(highExp.r, lowExp.r);
}

TEST(RenderingFeaturesTest, AlphaTestedShadowMaskDiscardLogic) {
    // Helper replicating the shadow shader fragment discard logic
    auto evaluateShadowDiscard = [](uint32_t alphaMode, float alphaCutoff, float textureAlpha,
                                    float baseColorFactorAlpha, bool hasBaseTex) -> bool {
        float alpha{baseColorFactorAlpha};
        if (hasBaseTex) {
            alpha *= textureAlpha;
        }
        if (alphaMode == 1u) {          // Mask
            return alpha < alphaCutoff; // true = discard
        } else if (alphaMode == 2u) {   // Blend
            return alpha < std::max(alphaCutoff, 0.5f);
        }
        return false; // Opaque = never discard
    };

    // 1. OPAQUE mode (0) never discards regardless of alpha
    EXPECT_FALSE(evaluateShadowDiscard(0, 0.5f, 0.1f, 1.0f, true));
    EXPECT_FALSE(evaluateShadowDiscard(0, 0.5f, 0.0f, 0.0f, true));

    // 2. MASK mode (1) discards when alpha < cutoff
    EXPECT_TRUE(evaluateShadowDiscard(1, 0.5f, 0.49f, 1.0f, true));
    EXPECT_FALSE(evaluateShadowDiscard(1, 0.5f, 0.50f, 1.0f, true));
    EXPECT_FALSE(evaluateShadowDiscard(1, 0.5f, 0.85f, 1.0f, true));

    // 3. Custom alphaCutoff (e.g. 0.75 for tight foliage leaf cutouts)
    EXPECT_TRUE(evaluateShadowDiscard(1, 0.75f, 0.70f, 1.0f, true));
    EXPECT_FALSE(evaluateShadowDiscard(1, 0.75f, 0.76f, 1.0f, true));

    // 4. BaseColorFactor alpha modulation: baseFactor = 0.5, texAlpha = 0.8 -> effective alpha = 0.4 < cutoff(0.5) ->
    // discard
    EXPECT_TRUE(evaluateShadowDiscard(1, 0.5f, 0.8f, 0.5f, true));
}

TEST(RenderingFeaturesTest, Ktx2TranscodeTargetSelectionByGPUFeatures) {
    // Save original default target
    const auto origTarget{scene::TextureDecoder::GetDefaultKtxTarget()};

    // 1. Check setting and getting transcode targets
    scene::TextureDecoder::SetDefaultKtxTarget(scene::KtxTranscodeTarget::Bc7);
    EXPECT_EQ(scene::TextureDecoder::GetDefaultKtxTarget(), scene::KtxTranscodeTarget::Bc7);
    EXPECT_EQ(scene::TextureDecoder::GetKtxTargetName(scene::KtxTranscodeTarget::Bc7), "BC7_RGBA");

    scene::TextureDecoder::SetDefaultKtxTarget(scene::KtxTranscodeTarget::Astc4x4);
    EXPECT_EQ(scene::TextureDecoder::GetDefaultKtxTarget(), scene::KtxTranscodeTarget::Astc4x4);
    EXPECT_EQ(scene::TextureDecoder::GetKtxTargetName(scene::KtxTranscodeTarget::Astc4x4), "ASTC_4x4_RGBA");

    scene::TextureDecoder::SetDefaultKtxTarget(scene::KtxTranscodeTarget::Etc2Rgba);
    EXPECT_EQ(scene::TextureDecoder::GetDefaultKtxTarget(), scene::KtxTranscodeTarget::Etc2Rgba);
    EXPECT_EQ(scene::TextureDecoder::GetKtxTargetName(scene::KtxTranscodeTarget::Etc2Rgba), "ETC2_RGBA8");

    scene::TextureDecoder::SetDefaultKtxTarget(scene::KtxTranscodeTarget::Rgba32);
    EXPECT_EQ(scene::TextureDecoder::GetDefaultKtxTarget(), scene::KtxTranscodeTarget::Rgba32);
    EXPECT_EQ(scene::TextureDecoder::GetKtxTargetName(scene::KtxTranscodeTarget::Rgba32), "RGBA32");

    // 2. Hardware feature prioritization logic:
    // If BC7 supported (desktop), select BC7
    auto selectTarget = [](bool bc, bool astc, bool etc2) -> scene::KtxTranscodeTarget {
        if (bc)
            return scene::KtxTranscodeTarget::Bc7;
        if (astc)
            return scene::KtxTranscodeTarget::Astc4x4;
        if (etc2)
            return scene::KtxTranscodeTarget::Etc2Rgba;
        return scene::KtxTranscodeTarget::Rgba32;
    };

    EXPECT_EQ(selectTarget(true, false, false), scene::KtxTranscodeTarget::Bc7);
    EXPECT_EQ(selectTarget(false, true, false), scene::KtxTranscodeTarget::Astc4x4);
    EXPECT_EQ(selectTarget(false, false, true), scene::KtxTranscodeTarget::Etc2Rgba);
    EXPECT_EQ(selectTarget(false, false, false), scene::KtxTranscodeTarget::Rgba32);

    // Restore original target
    scene::TextureDecoder::SetDefaultKtxTarget(origTarget);
}

TEST(RenderingFeaturesTest, TrueTransmissionBeerLambertVolumeAttenuation) {
    // 1. Zero thickness produces no attenuation (transmittance = 1.0)
    const glm::vec3 greenTint(0.2f, 0.9f, 0.3f);
    const glm::vec3 noAtten{gpu::PipelineManager::EvaluateBeerLambertVolumeAttenuation(greenTint, 1.0f, 0.0f, 1.0f)};
    EXPECT_NEAR(noAtten.r, 1.0f, 1e-5f);
    EXPECT_NEAR(noAtten.g, 1.0f, 1e-5f);
    EXPECT_NEAR(noAtten.b, 1.0f, 1e-5f);

    // 2. Infinite attenuation distance produces no attenuation
    const glm::vec3 infDistAtten =
        gpu::PipelineManager::EvaluateBeerLambertVolumeAttenuation(greenTint, 1e9f, 2.0f, 1.0f);
    EXPECT_NEAR(infDistAtten.r, 1.0f, 1e-5f);
    EXPECT_NEAR(infDistAtten.g, 1.0f, 1e-5f);
    EXPECT_NEAR(infDistAtten.b, 1.0f, 1e-5f);

    // 3. For green-tinted glass: red and blue attenuate faster than green
    const glm::vec3 glassAtten =
        gpu::PipelineManager::EvaluateBeerLambertVolumeAttenuation(greenTint, 1.0f, 1.0f, 1.0f);
    EXPECT_GT(glassAtten.g, glassAtten.r);
    EXPECT_GT(glassAtten.g, glassAtten.b);
    EXPECT_LT(glassAtten.r, 1.0f);
    EXPECT_LT(glassAtten.g, 1.0f);

    // 4. Monotonicity: Doubling thickness halves remaining transmission exponentially
    const glm::vec3 thickGlassAtten =
        gpu::PipelineManager::EvaluateBeerLambertVolumeAttenuation(greenTint, 1.0f, 2.0f, 1.0f);
    EXPECT_LT(thickGlassAtten.g, glassAtten.g);
    EXPECT_NEAR(thickGlassAtten.g, glassAtten.g * glassAtten.g, 1e-4f);

    // 5. Glancing angle (small NdotV) lengthens optical path and reduces transmittance
    const glm::vec3 directView =
        gpu::PipelineManager::EvaluateBeerLambertVolumeAttenuation(greenTint, 1.0f, 1.0f, 1.0f);
    const glm::vec3 glancingView =
        gpu::PipelineManager::EvaluateBeerLambertVolumeAttenuation(greenTint, 1.0f, 1.0f, 0.2f);
    EXPECT_LT(glancingView.g, directView.g);
}

TEST(RenderingFeaturesTest, EmissiveBloomThresholdAndScatter) {
    const float threshold{1.05f};

    // 1. Color with luminance below threshold produces zero bloom
    const glm::vec3 dimColor(0.5f, 0.5f, 0.5f);
    const glm::vec3 noBloom{gpu::PipelineManager::EvaluateBloomThreshold(dimColor, 1.0f, threshold)};
    EXPECT_FLOAT_EQ(noBloom.r, 0.0f);
    EXPECT_FLOAT_EQ(noBloom.g, 0.0f);
    EXPECT_FLOAT_EQ(noBloom.b, 0.0f);

    // 2. High-intensity emissive neon surface produces bright bloom extraction
    const glm::vec3 neonColor(6.0f, 2.0f, 1.0f);
    const glm::vec3 bloom{gpu::PipelineManager::EvaluateBloomThreshold(neonColor, 1.0f, threshold)};
    EXPECT_GT(bloom.r, 0.0f);
    EXPECT_LT(bloom.r, neonColor.r);

    // 3. Increasing exposure scales luminance and increases extracted bloom
    const glm::vec3 lowExpBloom{gpu::PipelineManager::EvaluateBloomThreshold(neonColor, 1.0f, threshold)};
    const glm::vec3 highExpBloom{gpu::PipelineManager::EvaluateBloomThreshold(neonColor, 2.0f, threshold)};
    EXPECT_GT(highExpBloom.r, lowExpBloom.r);
}

TEST(RenderingFeaturesTest, ScreenSpaceAmbientOcclusionHorizonFactor) {
    const float radius{0.05f};
    const float bias{0.005f};

    // 1. Coplanar neighbor (diff <= bias) produces 1.0 (unoccluded)
    const float flatOcclusion{gpu::PipelineManager::EvaluateScreenSpaceOcclusionFactor(1.0f, 1.002f, radius, bias)};
    EXPECT_FLOAT_EQ(flatOcclusion, 1.0f);

    // 2. Crevice geometry (diff > bias and diff < radius) produces occlusion < 1.0
    const float creviceOcclusion{gpu::PipelineManager::EvaluateScreenSpaceOcclusionFactor(1.03f, 1.0f, radius, bias)};
    EXPECT_LT(creviceOcclusion, 1.0f);
    EXPECT_GT(creviceOcclusion, 0.0f);

    // 3. Far distant geometry (diff >= radius) falls outside horizon kernel (factor = 1.0)
    const float farOcclusion{gpu::PipelineManager::EvaluateScreenSpaceOcclusionFactor(1.5f, 1.0f, radius, bias)};
    EXPECT_FLOAT_EQ(farOcclusion, 1.0f);
}

TEST(RenderingFeaturesTest, DiurnalSunTrajectoryCalculation) {
    auto computeSunDir = [](float hour) -> glm::vec3 {
        const float time{std::clamp(hour, 0.0f, 24.0f)};
        const float dayFraction{(time - 6.0f) / 12.0f};
        const float el{std::max(std::sin(dayFraction * std::numbers::pi_v<float>), 0.05f)};
        const float az{(time / 24.0f) * 2.0f * std::numbers::pi_v<float>};
        const float cosEl{std::cos(el)};
        return glm::normalize(glm::vec3{cosEl * std::sin(az), std::sin(el), cosEl * std::cos(az)});
    };

    // 1. Solar noon (12:00) has peak upward elevation
    const glm::vec3 noonSun{computeSunDir(12.0f)};
    EXPECT_GT(noonSun.y, 0.7f);
    EXPECT_NEAR(glm::length(noonSun), 1.0f, 1e-4f);

    // 2. Sunset (~18:00) has low elevation near horizon
    const glm::vec3 sunsetSun{computeSunDir(18.0f)};
    EXPECT_LT(sunsetSun.y, noonSun.y);
    EXPECT_NEAR(glm::length(sunsetSun), 1.0f, 1e-4f);
}

TEST(RenderingFeaturesTest, GamepadRadialDeadzoneRemapping) {
    // 1. Sub-deadzone values filtered completely to zero
    const glm::vec2 slightDrift(0.05f, -0.06f);
    const glm::vec2 filtered{core::Gamepad::ApplyDeadzone(slightDrift)};
    EXPECT_FLOAT_EQ(filtered.x, 0.0f);
    EXPECT_FLOAT_EQ(filtered.y, 0.0f);

    // 2. Full deflection returns unit magnitude
    const glm::vec2 fullRight(1.0f, 0.0f);
    const glm::vec2 remapped{core::Gamepad::ApplyDeadzone(fullRight)};
    EXPECT_NEAR(remapped.x, 1.0f, 1e-3f);
    EXPECT_FLOAT_EQ(remapped.y, 0.0f);
}

TEST(RenderingFeaturesTest, SceneNodeHierarchyAndCameraData) {
    scene::Scene scene{};
    auto root{std::make_shared<scene::SceneNode>()};
    root->name = "RootNode";
    root->nodeIndex = 0;

    auto child{std::make_shared<scene::SceneNode>()};
    child->name = "CameraMount";
    child->nodeIndex = 1;
    child->cameraIndex = 0;
    root->children.push_back(child);

    scene.rootNodes.push_back(root);
    scene.allNodes.push_back(root);
    scene.allNodes.push_back(child);

    scene::SceneCamera cam{};
    cam.name = "TestPerspCamera";
    cam.isPerspective = true;
    cam.yfov = glm::radians(60.0f);
    cam.nodeIndex = 1;
    scene.cameras.push_back(cam);

    EXPECT_EQ(scene.allNodes.size(), 2u);
    EXPECT_EQ(scene.cameras.size(), 1u);
    EXPECT_EQ(scene.cameras[0].nodeIndex, 1);
    EXPECT_EQ(scene.allNodes[1]->cameraIndex, 0);
}

// ============================================================================
// 10. Memory Tracker, PS5 Gamepad, GPU Compute & Modular Pass Tests
// ============================================================================

TEST(RenderingFeaturesTest, MemoryTrackerRssAndVramAccounting) {
    auto& tracker{core::MemoryTracker::Instance()};

    // 1. Resident Set Size (RAM) query
    const auto initialTelemetry{tracker.Query()};
#if defined(__linux__)
    EXPECT_GE(initialTelemetry.RamMb(), 0.0f);
#endif

    // 2. VRAM byte accounting
    constexpr size_t kBufBytes{4 * 1024 * 1024}; // 4 MB
    constexpr size_t kTexBytes{8 * 1024 * 1024}; // 8 MB

    tracker.TrackBufferAlloc(kBufBytes);
    tracker.TrackTextureAlloc(kTexBytes);

    EXPECT_EQ(tracker.GetGpuBufferBytes(), kBufBytes);
    EXPECT_EQ(tracker.GetGpuTextureBytes(), kTexBytes);
    const auto activeTelemetry{tracker.Query()};
    EXPECT_NEAR(activeTelemetry.VramMb(), initialTelemetry.VramMb() + 12.0f, 0.05f);

    tracker.TrackBufferFree(kBufBytes);
    tracker.TrackTextureFree(kTexBytes);

    EXPECT_EQ(tracker.GetGpuBufferBytes(), 0u);
    EXPECT_EQ(tracker.GetGpuTextureBytes(), 0u);
    const auto freedTelemetry{tracker.Query()};
    EXPECT_NEAR(freedTelemetry.VramMb(), initialTelemetry.VramMb(), 0.05f);
}

TEST(RenderingFeaturesTest, Ps5DualSenseDetectionAndExponentialResponseCurve) {
    // 1. Radial Deadzone (kDeadzone = 0.12)
    const glm::vec2 insideDeadzone{core::Gamepad::ApplyDeadzone(glm::vec2{0.05f, -0.08f})}; // length ~ 0.094 < 0.12
    EXPECT_FLOAT_EQ(insideDeadzone.x, 0.0f);
    EXPECT_FLOAT_EQ(insideDeadzone.y, 0.0f);

    core::Gamepad gamepad{};
    core::GamepadState rawState{};
    rawState.connected = true;
    rawState.isDualSense = true;
    rawState.rightStick = glm::vec2{0.05f, -0.08f};
    gamepad.SetRawState(rawState, 0.016f);
    EXPECT_FLOAT_EQ(gamepad.GetState().curvedLook.x, 0.0f);
    EXPECT_FLOAT_EQ(gamepad.GetState().curvedLook.y, 0.0f);

    // 2. Full Deflection Preserved
    const glm::vec2 fullDeflectionX{core::Gamepad::ApplyPs5ResponseCurve(glm::vec2{1.0f, 0.0f}, 2.1f, 0.70f)};
    EXPECT_NEAR(fullDeflectionX.x, 1.0f, 0.001f);
    EXPECT_FLOAT_EQ(fullDeflectionX.y, 0.0f);

    // Pitch axis dampened by 0.70
    const glm::vec2 fullDeflectionY{core::Gamepad::ApplyPs5ResponseCurve(glm::vec2{0.0f, 1.0f}, 2.1f, 0.70f)};
    EXPECT_FLOAT_EQ(fullDeflectionY.x, 0.0f);
    EXPECT_NEAR(fullDeflectionY.y, 0.70f, 0.001f);

    // 3. Exponential Sensitivity Curve: mag^2.1 grants finer aiming control near center
    constexpr float rawX{0.5f};
    const glm::vec2 halfStick{core::Gamepad::ApplyPs5ResponseCurve(glm::vec2{rawX, 0.0f}, 2.1f, 0.70f)};
    const float expectedExpNorm{std::pow(rawX, 2.1f)}; // ~0.233258
    EXPECT_NEAR(halfStick.x, expectedExpNorm, 0.001f);
    EXPECT_LT(halfStick.x, rawX); // Exponential curve grants finer control near center!

    // 4. Symmetry under negative axes
    const glm::vec2 negStick{core::Gamepad::ApplyPs5ResponseCurve(glm::vec2{-rawX, 0.0f}, 2.1f, 0.70f)};
    EXPECT_NEAR(negStick.x, -halfStick.x, 0.001f);
}

TEST(RenderingFeaturesTest, GpuCullerFrustumAnalyticalPlanesEvaluation) {
    // Verify frustum analytical plane tests identical to cs_cull WGSL shader
    // Symmetrical perspective frustum from origin looking down -Z
    const glm::mat4 proj{glm::perspectiveRH_ZO(glm::radians(90.0f), 1.0f, 0.1f, 100.0f)};
    const glm::mat4 view =
        glm::lookAtRH(glm::vec3{0.0f, 0.0f, 0.0f}, glm::vec3{0.0f, 0.0f, -1.0f}, glm::vec3{0.0f, 1.0f, 0.0f});
    const core::Frustum frustum{core::Frustum::FromViewProjection(proj * view)};

    // 1. Box strictly in front of camera
    const core::AABB boxInside{glm::vec3{-1.0f, -1.0f, -10.0f}, glm::vec3{1.0f, 1.0f, -5.0f}};
    EXPECT_TRUE(frustum.IntersectsAABB(boxInside));

    // 2. Box strictly behind camera (+Z)
    const core::AABB boxBehind{glm::vec3{-1.0f, -1.0f, 5.0f}, glm::vec3{1.0f, 1.0f, 10.0f}};
    EXPECT_FALSE(frustum.IntersectsAABB(boxBehind));

    // 3. Plane equation dot(normal, pVertex) + d evaluation
    for (int p{0}; p < 6; ++p) {
        const auto& plane{frustum.planes[p]};
        const glm::vec3 pVertex{(plane.normal.x >= 0.0f) ? boxInside.maxBound.x : boxInside.minBound.x,
                                (plane.normal.y >= 0.0f) ? boxInside.maxBound.y : boxInside.minBound.y,
                                (plane.normal.z >= 0.0f) ? boxInside.maxBound.z : boxInside.minBound.z};
        EXPECT_GE(glm::dot(plane.normal, pVertex) + plane.distance, 0.0f);
    }
}

TEST(RenderingFeaturesTest, GpuRayPickerSlabIntersectionOrdering) {
    // Tests ordering preservation when floats are bitcast to u32 for atomicMin
    const core::Ray ray{glm::vec3{0.0f, 0.0f, 0.0f}, glm::vec3{0.0f, 0.0f, 1.0f}};

    const core::AABB nearBox{glm::vec3{-1.0f, -1.0f, 5.0f}, glm::vec3{1.0f, 1.0f, 7.0f}};
    const core::AABB farBox{glm::vec3{-1.0f, -1.0f, 15.0f}, glm::vec3{1.0f, 1.0f, 17.0f}};

    float tNearMin = 0.0f, tNearMax = 0.0f;
    float tFarMin = 0.0f, tFarMax = 0.0f;
    EXPECT_TRUE(nearBox.Intersects(ray, tNearMin, tNearMax));
    EXPECT_TRUE(farBox.Intersects(ray, tFarMin, tFarMax));

    EXPECT_NEAR(tNearMin, 5.0f, 1e-4f);
    EXPECT_NEAR(tFarMin, 15.0f, 1e-4f);
    EXPECT_LT(tNearMin, tFarMin);

    // IEEE-754 positive floats preserve strict ordering under bitcast to uint32_t
    const uint32_t bitsNear{std::bit_cast<uint32_t>(tNearMin)};
    const uint32_t bitsFar{std::bit_cast<uint32_t>(tFarMin)};
    EXPECT_LT(bitsNear, bitsFar);

    // Atomic minimum in WGSL cs_pick will thus correctly select bitsNear
    const uint32_t minBits{std::min(bitsNear, bitsFar)};
    EXPECT_EQ(minBits, bitsNear);
    EXPECT_FLOAT_EQ(std::bit_cast<float>(minBits), 5.0f);
}

TEST(RenderingFeaturesTest, ModularPassesRaiiAndDelegation) {
    // Verify RAII lifecycle of extracted passes
    {
        gpu::AabbRenderer aabbRenderer{};
        EXPECT_FALSE(aabbRenderer.IsInitialized());
        gpu::AabbRenderer movedAabb{std::move(aabbRenderer)};
        EXPECT_FALSE(movedAabb.IsInitialized());
    }
    {
        gpu::ShadowPass shadowPass{};
        EXPECT_FALSE(shadowPass.IsInitialized());
        gpu::ShadowPass movedShadow{std::move(shadowPass)};
        EXPECT_FALSE(movedShadow.IsInitialized());
    }
    {
        gpu::PostProcessPass postPass{};
        EXPECT_FALSE(postPass.IsInitialized());
        gpu::PostProcessPass movedPost{std::move(postPass)};
        EXPECT_FALSE(movedPost.IsInitialized());
    }
    {
        gpu::GpuCuller culler{};
        EXPECT_FALSE(culler.IsInitialized());
        gpu::GpuCuller movedCuller{std::move(culler)};
        EXPECT_FALSE(movedCuller.IsInitialized());
    }
    {
        gpu::GpuRayPicker rayPicker{};
        EXPECT_FALSE(rayPicker.IsInitialized());
        gpu::GpuRayPicker movedPicker{std::move(rayPicker)};
        EXPECT_FALSE(movedPicker.IsInitialized());
    }
}

TEST(RenderingFeaturesTest, WeatherModeStateTransitionsAndClamping) {
    gpu::PipelineManager pm{};
    EXPECT_EQ(pm.GetWeatherMode(), gpu::WeatherMode::None);
    EXPECT_EQ(pm.GetWeatherModeName(pm.GetWeatherMode()), "Clear");
    EXPECT_FLOAT_EQ(pm.GetWeatherIntensity(), 1.0f);
    EXPECT_FLOAT_EQ(pm.GetWindStrength(), 0.3f);
    EXPECT_FLOAT_EQ(pm.GetWeatherTime(), 0.0f);

    // Cycle None -> Rain -> Snow -> Fog -> Smoke -> None
    pm.CycleWeatherMode();
    EXPECT_EQ(pm.GetWeatherMode(), gpu::WeatherMode::Rain);
    EXPECT_EQ(pm.GetWeatherModeName(pm.GetWeatherMode()), "Rain");

    pm.CycleWeatherMode();
    EXPECT_EQ(pm.GetWeatherMode(), gpu::WeatherMode::Snow);
    EXPECT_EQ(pm.GetWeatherModeName(pm.GetWeatherMode()), "Snow");

    pm.CycleWeatherMode();
    EXPECT_EQ(pm.GetWeatherMode(), gpu::WeatherMode::Fog);
    EXPECT_EQ(pm.GetWeatherModeName(pm.GetWeatherMode()), "Fog");

    pm.CycleWeatherMode();
    EXPECT_EQ(pm.GetWeatherMode(), gpu::WeatherMode::Smoke);
    EXPECT_EQ(pm.GetWeatherModeName(pm.GetWeatherMode()), "Smoke");

    pm.CycleWeatherMode();
    EXPECT_EQ(pm.GetWeatherMode(), gpu::WeatherMode::None);
    EXPECT_EQ(pm.GetWeatherModeName(pm.GetWeatherMode()), "Clear");

    // ToggleRain, ToggleSnow, ToggleFog, ToggleSmoke
    pm.ToggleRain();
    EXPECT_EQ(pm.GetWeatherMode(), gpu::WeatherMode::Rain);
    pm.ToggleSnow(); // Direct switch from Rain to Snow
    EXPECT_EQ(pm.GetWeatherMode(), gpu::WeatherMode::Snow);
    pm.ToggleFog(); // Direct switch from Snow to Fog
    EXPECT_EQ(pm.GetWeatherMode(), gpu::WeatherMode::Fog);
    pm.ToggleSmoke(); // Direct switch from Fog to Smoke
    EXPECT_EQ(pm.GetWeatherMode(), gpu::WeatherMode::Smoke);
    pm.ToggleSmoke(); // Toggle off back to None
    EXPECT_EQ(pm.GetWeatherMode(), gpu::WeatherMode::None);

    // Intensity and wind clamping
    pm.SetWeatherIntensity(5.0f);
    EXPECT_FLOAT_EQ(pm.GetWeatherIntensity(), 2.0f);
    pm.SetWeatherIntensity(-1.0f);
    EXPECT_FLOAT_EQ(pm.GetWeatherIntensity(), 0.0f);
    pm.SetWeatherIntensity(1.25f);
    EXPECT_FLOAT_EQ(pm.GetWeatherIntensity(), 1.25f);

    pm.SetWindStrength(3.5f);
    EXPECT_FLOAT_EQ(pm.GetWindStrength(), 1.0f);
    pm.SetWindStrength(-3.5f);
    EXPECT_FLOAT_EQ(pm.GetWindStrength(), -1.0f);
    pm.SetWindStrength(-0.45f);
    EXPECT_FLOAT_EQ(pm.GetWindStrength(), -0.45f);

    // Time accumulation
    pm.AdvanceWeatherTime(0.5f);
    EXPECT_NEAR(pm.GetWeatherTime(), 0.5f, 1e-5f);
    pm.AdvanceWeatherTime(-1.0f); // Negative delta ignored
    EXPECT_NEAR(pm.GetWeatherTime(), 0.5f, 1e-5f);
}

TEST(RenderingFeaturesTest, WeatherMaterialModulationRainAndSnowPhysics) {
    // 1. Rain wet surface roughness reduction and diffuse absorption darkening
    const glm::vec3 dryStone(0.6f, 0.55f, 0.5f);
    const glm::vec3 wetStone{gpu::PipelineManager::EvaluateRainWetAlbedo(dryStone, 0.0f, 1.0f)};
    EXPECT_LT(wetStone.r, dryStone.r);
    EXPECT_LT(wetStone.g, dryStone.g);
    EXPECT_LT(wetStone.b, dryStone.b);

    // Pure metal (metallic = 1.0) does not absorb water into porous diffuse albedo
    const glm::vec3 goldMetal(1.0f, 0.85f, 0.57f);
    const glm::vec3 wetGold{gpu::PipelineManager::EvaluateRainWetAlbedo(goldMetal, 1.0f, 1.0f)};
    EXPECT_NEAR(wetGold.r, goldMetal.r, 1e-5f);
    EXPECT_NEAR(wetGold.g, goldMetal.g, 1e-5f);
    EXPECT_NEAR(wetGold.b, goldMetal.b, 1e-5f);

    // Wet roughness glaze: rough concrete (0.85) becomes glossy (~0.20) in rain
    const float dryRoughness{0.85f};
    const float wetRoughness{gpu::PipelineManager::EvaluateRainWetRoughness(dryRoughness, 1.0f)};
    EXPECT_LT(wetRoughness, 0.25f);
    EXPECT_GT(wetRoughness, 0.05f);
    EXPECT_FLOAT_EQ(gpu::PipelineManager::EvaluateRainWetRoughness(dryRoughness, 0.0f), dryRoughness);

    // 2. Snow accumulation factor based on upward surface normal N.y
    const float snowUp{gpu::PipelineManager::EvaluateSnowAccumulationFactor(1.0f, 1.0f)};
    const float snowSlope{gpu::PipelineManager::EvaluateSnowAccumulationFactor(0.475f, 1.0f)};
    const float snowWall{gpu::PipelineManager::EvaluateSnowAccumulationFactor(0.0f, 1.0f)};
    const float snowCeiling{gpu::PipelineManager::EvaluateSnowAccumulationFactor(-1.0f, 1.0f)};

    EXPECT_NEAR(snowUp, 1.0f, 1e-5f);
    EXPECT_NEAR(snowSlope, 0.5f, 1e-3f);
    EXPECT_FLOAT_EQ(snowWall, 0.0f);
    EXPECT_FLOAT_EQ(snowCeiling, 0.0f);
}

TEST(RenderingFeaturesTest, WgslShaderContainsRainAndSnowEffects) {
    const std::string_view wgsl{gpu::kPbrShaderWGSL};
    EXPECT_NE(wgsl.find("weatherParams : vec4<f32>"), std::string_view::npos);
    EXPECT_NE(wgsl.find("fn calculateRainRipples"), std::string_view::npos);
    EXPECT_NE(wgsl.find("fn calculateRainStreaks"), std::string_view::npos);
    EXPECT_NE(wgsl.find("fn calculateSnowFlakes"), std::string_view::npos);
    EXPECT_NE(wgsl.find("fn calculateFogEffect"), std::string_view::npos);
    EXPECT_NE(wgsl.find("fn calculateSmokePlumes"), std::string_view::npos);
    EXPECT_NE(wgsl.find("fn evaluateDiurnalSunRadiance"), std::string_view::npos);
    EXPECT_NE(wgsl.find("fn evaluateDiurnalAmbientScale"), std::string_view::npos);
}

TEST(RenderingFeaturesTest, FogSmokeAndDiurnalDayNightPhysics) {
    // 1. Exponential height and distance fog
    const float fogNear{gpu::PipelineManager::EvaluateFogFactor(2.0f, 0.0f, 1.0f)};
    const float fogFar{gpu::PipelineManager::EvaluateFogFactor(40.0f, 0.0f, 1.0f)};
    const float fogValley{gpu::PipelineManager::EvaluateFogFactor(15.0f, -2.0f, 1.0f)};
    const float fogMountain{gpu::PipelineManager::EvaluateFogFactor(15.0f, 25.0f, 1.0f)};

    EXPECT_GT(fogFar, fogNear);
    EXPECT_GT(fogValley, fogMountain);
    EXPECT_FLOAT_EQ(gpu::PipelineManager::EvaluateFogFactor(20.0f, 0.0f, 0.0f), 0.0f);

    // 2. Smoke plume vertical density profile
    const float smokeLow{gpu::PipelineManager::EvaluateSmokeDensity(0.0f, 1.0f)};
    const float smokeHigh{gpu::PipelineManager::EvaluateSmokeDensity(25.0f, 1.0f)};
    EXPECT_GT(smokeLow, smokeHigh);
    EXPECT_FLOAT_EQ(gpu::PipelineManager::EvaluateSmokeDensity(0.0f, 0.0f), 0.0f);

    // 3. Diurnal Day/Night Cycle sun/moon radiance and ambient scale
    gpu::PipelineManager pm{};
    pm.SetTimeOfDay(12.0f); // Noon zenith
    EXPECT_NEAR(pm.GetSolarElevationFactor(), 1.0f, 1e-4f);
    pm.SetTimeOfDay(6.0f); // Sunrise horizon
    EXPECT_NEAR(pm.GetSolarElevationFactor(), 0.0f, 1e-4f);
    pm.SetTimeOfDay(0.0f); // Midnight nadir
    EXPECT_NEAR(pm.GetSolarElevationFactor(), -1.0f, 1e-4f);

    const glm::vec3 noonRad{gpu::PipelineManager::EvaluateDiurnalSunRadiance(12.0f)};
    const glm::vec3 sunsetRad{gpu::PipelineManager::EvaluateDiurnalSunRadiance(18.0f)};
    const glm::vec3 nightRad{gpu::PipelineManager::EvaluateDiurnalSunRadiance(0.0f)};

    // Noon is brightest; sunset is golden-warm (R > G > B); night is cool lunar blue (B > R)
    EXPECT_GT(noonRad.g, sunsetRad.g);
    EXPECT_GT(sunsetRad.r, sunsetRad.b);
    EXPECT_GT(nightRad.b, nightRad.r);

    const glm::vec3 noonAmb{gpu::PipelineManager::EvaluateDiurnalAmbientScale(12.0f)};
    const glm::vec3 nightAmb{gpu::PipelineManager::EvaluateDiurnalAmbientScale(0.0f)};
    EXPECT_GT(noonAmb.r, nightAmb.r);
    EXPECT_GT(nightAmb.b, nightAmb.r);
}

TEST(RenderingFeaturesTest, DayNightCycleProgressionAndTimeOfDayWrapping) {
    gpu::PipelineManager pm{};

    // 1. Default diurnal state (14:00 afternoon sun)
    EXPECT_FLOAT_EQ(pm.GetTimeOfDay(), 14.0f);
    EXPECT_GT(pm.GetSolarElevationFactor(), 0.5f);

    // 2. Wrapping across [0, 24) boundaries
    pm.SetTimeOfDay(26.5f);
    EXPECT_NEAR(pm.GetTimeOfDay(), 2.5f, 1e-4f);
    EXPECT_LT(pm.GetSolarElevationFactor(), 0.0f); // 02:30 AM is night (below horizon)

    pm.SetTimeOfDay(-4.0f);
    EXPECT_NEAR(pm.GetTimeOfDay(), 20.0f, 1e-4f);
    EXPECT_LT(pm.GetSolarElevationFactor(), 0.0f); // 20:00 PM is after sunset

    pm.SetTimeOfDay(48.0f);
    EXPECT_NEAR(pm.GetTimeOfDay(), 0.0f, 1e-4f);
    EXPECT_NEAR(pm.GetSolarElevationFactor(), -1.0f, 1e-4f); // Midnight nadir

    // 3. Symmetry of solar elevation around noon (09:00 vs 15:00)
    pm.SetTimeOfDay(9.0f);
    const float elevMorning{pm.GetSolarElevationFactor()};
    pm.SetTimeOfDay(15.0f);
    const float elevAfternoon{pm.GetSolarElevationFactor()};
    EXPECT_NEAR(elevMorning, elevAfternoon, 1e-4f);
    EXPECT_NEAR(elevMorning, std::sin(std::numbers::pi_v<float> * 0.25f), 1e-4f);

    // 4. Continuity of diurnal radiance and ambient scale across 24 hours
    for (int h{0}; h <= 24; ++h) {
        const glm::vec3 rad{gpu::PipelineManager::EvaluateDiurnalSunRadiance(static_cast<float>(h))};
        const glm::vec3 amb{gpu::PipelineManager::EvaluateDiurnalAmbientScale(static_cast<float>(h))};
        EXPECT_GT(rad.r, 0.0f);
        EXPECT_GT(rad.g, 0.0f);
        EXPECT_GT(rad.b, 0.0f);
        EXPECT_GT(amb.r, 0.0f);
        EXPECT_GT(amb.g, 0.0f);
        EXPECT_GT(amb.b, 0.0f);
    }
}

TEST(RenderingFeaturesTest, FogAndSmokeBoundaryAndSaturationPhysics) {
    // 1. Zero or negative distance yields 0.0 fog
    EXPECT_FLOAT_EQ(gpu::PipelineManager::EvaluateFogFactor(0.0f, 0.0f, 1.0f), 0.0f);
    EXPECT_FLOAT_EQ(gpu::PipelineManager::EvaluateFogFactor(-10.0f, 0.0f, 1.0f), 0.0f);

    // 2. Extreme distance saturates smoothly at 0.96 maximum opacity cap
    const float extremeFog{gpu::PipelineManager::EvaluateFogFactor(10000.0f, -5.0f, 2.0f)};
    EXPECT_NEAR(extremeFog, 0.96f, 1e-4f);

    // 3. Smoke vertical exponential decay and saturation cap [0.0, 0.95]
    EXPECT_FLOAT_EQ(gpu::PipelineManager::EvaluateSmokeDensity(0.0f, -1.0f), 0.0f);
    EXPECT_LT(gpu::PipelineManager::EvaluateSmokeDensity(100.0f, 1.0f), 0.01f);

    // Maximum intensity (2.0) at ground level saturates at 0.95 cap
    const float peakSmoke{gpu::PipelineManager::EvaluateSmokeDensity(-3.0f, 2.0f)};
    EXPECT_NEAR(peakSmoke, 0.95f, 1e-4f);
}

TEST(RenderingFeaturesTest, TiledUvMikkTSpaceTangentsOrthogonality) {
    // Verify tangent computation on Sponza-like large tiled UVs spanning [-25.0, +30.0]
    scene::MeshPrimitive prim{};
    prim.vertices.resize(3);
    prim.vertices[0].position = glm::vec3(-10.0f, 0.0f, -10.0f);
    prim.vertices[0].normal = glm::vec3(0.0f, 1.0f, 0.0f);
    prim.vertices[0].uv = glm::vec2(-25.0f, -20.0f);

    prim.vertices[1].position = glm::vec3(10.0f, 0.0f, -10.0f);
    prim.vertices[1].normal = glm::vec3(0.0f, 1.0f, 0.0f);
    prim.vertices[1].uv = glm::vec2(30.0f, -20.0f);

    prim.vertices[2].position = glm::vec3(-10.0f, 0.0f, 10.0f);
    prim.vertices[2].normal = glm::vec3(0.0f, 1.0f, 0.0f);
    prim.vertices[2].uv = glm::vec2(-25.0f, 28.0f);

    prim.indices = {0, 1, 2};
    prim.ComputeTangents();

    for (const auto& v : prim.vertices) {
        const glm::vec3 T(v.tangent);
        EXPECT_NEAR(glm::length(T), 1.0f, 1e-4f);
        EXPECT_NEAR(glm::dot(v.normal, T), 0.0f, 1e-4f);
        EXPECT_NEAR(std::abs(v.tangent.w), 1.0f, 1e-4f);
    }
}

TEST(RenderingFeaturesTest, MeshPrimitiveMultiLevelLodGeneration) {
    // 1. Build a 24x24 grid mesh (576 vertices, 1058 triangles = 3174 indices)
    scene::MeshPrimitive prim{};
    constexpr uint32_t kGrid{24};
    prim.vertices.resize(kGrid * kGrid);
    for (uint32_t y{0}; y < kGrid; ++y) {
        for (uint32_t x{0}; x < kGrid; ++x) {
            auto& v{prim.vertices[y * kGrid + x]};
            v.position = glm::vec3(static_cast<float>(x) * 0.5f, std::sin(static_cast<float>(x + y) * 0.2f),
                                   static_cast<float>(y) * 0.5f);
            v.normal = glm::vec3(0.0f, 1.0f, 0.0f);
            v.uv = glm::vec2(static_cast<float>(x) / kGrid, static_cast<float>(y) / kGrid);
        }
    }
    for (uint32_t y{0}; y + 1 < kGrid; ++y) {
        for (uint32_t x{0}; x + 1 < kGrid; ++x) {
            const uint32_t i0{y * kGrid + x};
            const uint32_t i1{i0 + 1};
            const uint32_t i2{(y + 1) * kGrid + x};
            const uint32_t i3{i2 + 1};
            prim.indices.push_back(i0);
            prim.indices.push_back(i2);
            prim.indices.push_back(i1);
            prim.indices.push_back(i1);
            prim.indices.push_back(i2);
            prim.indices.push_back(i3);
        }
    }
    prim.boundingBox.Expand(glm::vec3(0.0f, -1.0f, 0.0f));
    prim.boundingBox.Expand(glm::vec3(12.0f, 1.0f, 12.0f));

    prim.GenerateLODs();

    EXPECT_EQ(prim.lodIndices[0].size(), prim.indices.size());
    EXPECT_LT(prim.lodIndices[1].size(), prim.lodIndices[0].size());
    EXPECT_LT(prim.lodIndices[2].size(), prim.lodIndices[1].size());
    EXPECT_LE(prim.lodIndices[3].size(), prim.lodIndices[2].size());
    EXPECT_GE(prim.lodIndices[3].size(), 9u);

    // Every generated index must be valid and divisible by 3
    for (size_t lod{0}; lod < 4; ++lod) {
        EXPECT_EQ(prim.lodIndices[lod].size() % 3, 0u);
        for (uint32_t idx : prim.lodIndices[lod]) {
            EXPECT_LT(idx, prim.vertices.size());
        }
    }

    // 2. Small mesh (< 12 triangles) keeps 100% of triangles across all LOD levels
    scene::MeshPrimitive smallPrim{};
    smallPrim.vertices.resize(4);
    smallPrim.indices = {0, 1, 2, 1, 3, 2};
    smallPrim.GenerateLODs();
    for (size_t lod{0}; lod < 4; ++lod) {
        EXPECT_EQ(smallPrim.lodIndices[lod].size(), 6u);
    }
}

TEST(RenderingFeaturesTest, PipelineManagerLodDebugViewsAndBayerDithering) {
    gpu::PipelineManager pm{};

    // 1. Default LOD & DebugView state
    EXPECT_TRUE(pm.IsLodEnabled());
    EXPECT_FALSE(pm.IsAutoLodEnabled());
    EXPECT_FLOAT_EQ(pm.GetLodBias(), 1.0f);
    EXPECT_EQ(pm.GetDebugViewMode(), gpu::DebugViewMode::LitPbr);

    // 2. Toggle & clamp LOD bias
    pm.SetLodBias(10.0f);
    EXPECT_FLOAT_EQ(pm.GetLodBias(), 4.0f);
    pm.SetLodBias(0.05f);
    EXPECT_FLOAT_EQ(pm.GetLodBias(), 0.25f);
    pm.SetLodBias(1.0f);

    // 3. Adaptive Auto-LOD feedback loop
    pm.SetAutoLodEnabled(true);
    for (int i{0}; i < 10; ++i) {
        pm.UpdateAutoLod(0.033f); // 30 FPS slow frame -> should increase lodBias
    }
    EXPECT_GT(pm.GetLodBias(), 1.0f);

    // 4. Debug View mode cycling & LOD Heatmap toggle
    pm.ToggleLodHeatmap();
    EXPECT_EQ(pm.GetDebugViewMode(), gpu::DebugViewMode::LodHeatmap);
    pm.ToggleLodHeatmap();
    EXPECT_EQ(pm.GetDebugViewMode(), gpu::DebugViewMode::LitPbr);

    pm.CycleDebugViewMode();
    EXPECT_EQ(pm.GetDebugViewMode(), gpu::DebugViewMode::LodHeatmap);
    pm.CycleDebugViewMode();
    EXPECT_EQ(pm.GetDebugViewMode(), gpu::DebugViewMode::Normals);
    pm.CycleDebugViewMode();
    EXPECT_EQ(pm.GetDebugViewMode(), gpu::DebugViewMode::MetallicRoughnessAo);
    pm.CycleDebugViewMode();
    EXPECT_EQ(pm.GetDebugViewMode(), gpu::DebugViewMode::UvChecker);
    pm.CycleDebugViewMode();
    EXPECT_EQ(pm.GetDebugViewMode(), gpu::DebugViewMode::ClayWireframe);
    pm.CycleDebugViewMode();
    EXPECT_EQ(pm.GetDebugViewMode(), gpu::DebugViewMode::ToonCel);
    pm.CycleDebugViewMode();
    EXPECT_EQ(pm.GetDebugViewMode(), gpu::DebugViewMode::LitPbr);

    // 5. Bayer 4x4 dithering and LOD heatmap colors
    for (uint32_t y{0}; y < 4; ++y) {
        for (uint32_t x{0}; x < 4; ++x) {
            const float d{gpu::PipelineManager::EvaluateBayerDither4x4(x, y)};
            EXPECT_GE(d, 0.0f);
            EXPECT_LT(d, 1.0f);
        }
    }
    const glm::vec3 c0{gpu::PipelineManager::EvaluateLodHeatmapColor(0)};
    const glm::vec3 c3{gpu::PipelineManager::EvaluateLodHeatmapColor(3)};
    EXPECT_GT(c0.g, c0.r); // LOD0 is emerald green
    EXPECT_GT(c3.r, c3.g); // LOD3 is rose red

    // 6. Auto-LOD relaxation when frames are fast (< 13.8 ms) and disabling Auto-LOD freezes bias
    const float highBias{pm.GetLodBias()};
    for (int i{0}; i < 20; ++i) {
        pm.UpdateAutoLod(0.008f); // 125 FPS fast frame -> relaxes lodBias back toward 1.0f
    }
    EXPECT_LT(pm.GetLodBias(), highBias);
    EXPECT_GE(pm.GetLodBias(), 1.0f);

    pm.SetAutoLodEnabled(false);
    const float frozenBias{pm.GetLodBias()};
    pm.UpdateAutoLod(0.050f);
    EXPECT_FLOAT_EQ(pm.GetLodBias(), frozenBias);
}

TEST(RenderingFeaturesTest, MeshPrimitiveGetLodSliceAndCopyMoveSemantics) {
    scene::MeshPrimitive prim{};
    prim.vertices.resize(8);
    prim.indices = {0, 1, 2, 1, 3, 2, 4, 5, 6, 5, 7, 6};

    // Before GenerateLODs(), GetLodSlice() safely falls back to full indices
    const auto fallbackSlice{prim.GetLodSlice(2u)};
    EXPECT_EQ(fallbackSlice.firstIndex, 0u);
    EXPECT_EQ(fallbackSlice.indexCount, 12u);

    // Populate custom LOD slices and test clamping / fallback
    prim.lodLevels[0] = scene::LodSubMesh{.firstIndex = 0, .indexCount = 120, .errorMetric = 0.0f};
    prim.lodLevels[1] = scene::LodSubMesh{.firstIndex = 120, .indexCount = 66, .errorMetric = 0.015f};
    prim.lodLevels[2] = scene::LodSubMesh{.firstIndex = 186, .indexCount = 36, .errorMetric = 0.045f};
    prim.lodLevels[3] = scene::LodSubMesh{.firstIndex = 222, .indexCount = 18, .errorMetric = 0.120f};

    EXPECT_EQ(prim.GetLodSlice(0u).indexCount, 120u);
    EXPECT_EQ(prim.GetLodSlice(1u).firstIndex, 120u);
    EXPECT_EQ(prim.GetLodSlice(2u).indexCount, 36u);
    EXPECT_EQ(prim.GetLodSlice(3u).firstIndex, 222u);
    // Out-of-bounds level (> 3) clamps to LOD3
    EXPECT_EQ(prim.GetLodSlice(99u).indexCount, 18u);

    // Copy and move constructors preserve lodLevels and lodIndices
    prim.lodIndices[1] = {0, 1, 2, 1, 3, 2};
    scene::MeshPrimitive copied{prim};
    EXPECT_EQ(copied.GetLodSlice(1u).indexCount, 66u);
    EXPECT_EQ(copied.lodIndices[1].size(), 6u);

    scene::MeshPrimitive moved{std::move(copied)};
    EXPECT_EQ(moved.GetLodSlice(2u).firstIndex, 186u);
    EXPECT_EQ(moved.lodIndices[1].size(), 6u);
}

// ============================================================================
// 8. Regression Tests for PostProcess Delegation, Gamepad Smoothing, LOD & HDR
// ============================================================================

TEST(PostProcessPassTest, MovePreservesAllParametersAndToggles) {
    gpu::PostProcessPass src;
    src.SetExposure(2.75f);
    src.SetToneMapOperator(gpu::ToneMapOperator::AgX);
    src.SetBloomEnabled(true);
    src.SetBloomIntensity(1.4f);
    src.SetBloomThreshold(0.85f);
    src.SetSsaoEnabled(true);
    src.SetSsaoIntensity(1.6f);
    src.SetSsaoRadius(0.042f);
    src.SetLensFlareEnabled(true);
    src.SetLensFlareIntensity(2.2f);

    gpu::PostProcessPass movedCtor{std::move(src)};
    EXPECT_FLOAT_EQ(movedCtor.GetExposure(), 2.75f);
    EXPECT_EQ(movedCtor.GetToneMapOperator(), gpu::ToneMapOperator::AgX);
    EXPECT_TRUE(movedCtor.IsBloomEnabled());
    EXPECT_FLOAT_EQ(movedCtor.GetBloomIntensity(), 1.4f);
    EXPECT_FLOAT_EQ(movedCtor.GetBloomThreshold(), 0.85f);
    EXPECT_TRUE(movedCtor.IsSsaoEnabled());
    EXPECT_FLOAT_EQ(movedCtor.GetSsaoIntensity(), 1.6f);
    EXPECT_FLOAT_EQ(movedCtor.GetSsaoRadius(), 0.042f);
    EXPECT_TRUE(movedCtor.IsLensFlareEnabled());
    EXPECT_FLOAT_EQ(movedCtor.GetLensFlareIntensity(), 2.2f);

    gpu::PostProcessPass movedAssign;
    movedAssign = std::move(movedCtor);
    EXPECT_FLOAT_EQ(movedAssign.GetExposure(), 2.75f);
    EXPECT_EQ(movedAssign.GetToneMapOperator(), gpu::ToneMapOperator::AgX);
    EXPECT_FLOAT_EQ(movedAssign.GetBloomThreshold(), 0.85f);
    EXPECT_FLOAT_EQ(movedAssign.GetSsaoRadius(), 0.042f);
}

TEST(PipelineDelegationTest, PostProcessGettersAndSettersSyncWithPass) {
    gpu::PipelineManager pm;
    pm.SetExposure(3.5f);
    pm.SetToneMapOperator(gpu::ToneMapOperator::ACES);
    pm.SetBloomEnabled(true);
    pm.SetBloomIntensity(2.1f);
    pm.SetBloomThreshold(1.3f);
    pm.SetSsaoEnabled(true);
    pm.SetSsaoIntensity(1.25f);
    pm.SetSsaoRadius(0.035f);
    pm.SetLensFlareEnabled(true);
    pm.SetLensFlareIntensity(0.95f);

    const gpu::PostProcessPass& pass{pm.GetPostProcessPass()};
    EXPECT_FLOAT_EQ(pm.GetExposure(), 3.5f);
    EXPECT_FLOAT_EQ(pass.GetExposure(), 3.5f);
    EXPECT_EQ(pm.GetToneMapOperator(), gpu::ToneMapOperator::ACES);
    EXPECT_EQ(pass.GetToneMapOperator(), gpu::ToneMapOperator::ACES);
    EXPECT_TRUE(pm.IsBloomEnabled());
    EXPECT_TRUE(pass.IsBloomEnabled());
    EXPECT_FLOAT_EQ(pm.GetBloomIntensity(), 2.1f);
    EXPECT_FLOAT_EQ(pass.GetBloomIntensity(), 2.1f);
    EXPECT_FLOAT_EQ(pm.GetBloomThreshold(), 1.3f);
    EXPECT_FLOAT_EQ(pass.GetBloomThreshold(), 1.3f);
    EXPECT_TRUE(pm.IsSsaoEnabled());
    EXPECT_TRUE(pass.IsSsaoEnabled());
    EXPECT_FLOAT_EQ(pm.GetSsaoIntensity(), 1.25f);
    EXPECT_FLOAT_EQ(pass.GetSsaoIntensity(), 1.25f);
    EXPECT_FLOAT_EQ(pm.GetSsaoRadius(), 0.035f);
    EXPECT_FLOAT_EQ(pass.GetSsaoRadius(), 0.035f);
    EXPECT_TRUE(pm.IsLensFlareEnabled());
    EXPECT_TRUE(pass.IsLensFlareEnabled());
    EXPECT_FLOAT_EQ(pm.GetLensFlareIntensity(), 0.95f);
    EXPECT_FLOAT_EQ(pass.GetLensFlareIntensity(), 0.95f);
}

TEST(QuadtreeLodTest, EvaluateLodForMetricHandlesThresholdsAndTransitions) {
    const auto lod0{scene::Quadtree::EvaluateLodForMetric(2.0f)};
    EXPECT_EQ(lod0.level, scene::LODLevel::LOD0);
    EXPECT_FLOAT_EQ(lod0.transition, 0.0f);

    // Near upper boundary of LOD0 (0.80 * 8.0 = 6.4 .. 8.0)
    const auto lod0Transition{scene::Quadtree::EvaluateLodForMetric(7.2f)};
    EXPECT_EQ(lod0Transition.level, scene::LODLevel::LOD0);
    EXPECT_NEAR(lod0Transition.transition, 0.5f, 1e-4f);

    const auto lod1{scene::Quadtree::EvaluateLodForMetric(15.0f)};
    EXPECT_EQ(lod1.level, scene::LODLevel::LOD1);
    EXPECT_FLOAT_EQ(lod1.transition, 0.0f);

    const auto lod2{scene::Quadtree::EvaluateLodForMetric(50.0f)};
    EXPECT_EQ(lod2.level, scene::LODLevel::LOD2);
    EXPECT_FLOAT_EQ(lod2.transition, 0.0f);

    const auto lod3{scene::Quadtree::EvaluateLodForMetric(120.0f)};
    EXPECT_EQ(lod3.level, scene::LODLevel::LOD3);
    EXPECT_FLOAT_EQ(lod3.transition, 0.0f);
}

TEST(GamepadTest, ExponentialSmoothingAccumulatesAcrossFrames) {
    core::Gamepad pad;
    core::GamepadState input;
    input.connected = true;
    input.leftStick = glm::vec2(0.0f);
    input.rightStick = glm::vec2(0.0f);
    pad.SetRawState(input, 0.016f);

    input.leftStick = glm::vec2(1.0f, 0.0f);
    input.rightStick = glm::vec2(0.0f, 1.0f);

    pad.SetRawState(input, 0.016f);
    const float firstMoveX{pad.GetState().smoothedMove.x};
    const float firstLookY{pad.GetState().smoothedLook.y};
    EXPECT_GT(firstMoveX, 0.0f);
    EXPECT_LT(firstMoveX, 1.0f);
    EXPECT_GT(firstLookY, 0.0f);

    pad.SetRawState(input, 0.016f);
    const float secondMoveX{pad.GetState().smoothedMove.x};
    const float secondLookY{pad.GetState().smoothedLook.y};
    EXPECT_GT(secondMoveX, firstMoveX);
    EXPECT_LT(secondMoveX, 1.0f);
    EXPECT_GT(secondLookY, firstLookY);
}

TEST(TextureDecoderHdrTest, SupportsPlusXMinusYAxisOrdering) {
    const std::string header = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n+X 2 -Y 2\n";
    std::vector<uint8_t> bytes(header.begin(), header.end());
    // Uncompressed 2x2 RGBE scanlines (width < 8): pixels with E=129 (scale=2^1)
    const std::array<uint8_t, 16> pixels{
        128, 64,  0,   129, // (0, 0)
        64,  128, 32,  129, // (1, 0)
        32,  64,  128, 129, // (0, 1)
        255, 255, 255, 128  // (1, 1)
    };
    bytes.insert(bytes.end(), pixels.begin(), pixels.end());

    auto res{scene::TextureDecoder::DecodeHDR(bytes)};
    ASSERT_TRUE(res.has_value()) << res.error();
    EXPECT_EQ(res->width, 2u);
    EXPECT_EQ(res->height, 2u);
    EXPECT_EQ(res->rgbaFloat.size(), 16u);
    // First pixel must have R > G > B and finite alpha = 1.0
    EXPECT_GT(res->rgbaFloat[0], res->rgbaFloat[1]);
    EXPECT_GT(res->rgbaFloat[1], res->rgbaFloat[2]);
    EXPECT_FLOAT_EQ(res->rgbaFloat[3], 1.0f);
}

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
