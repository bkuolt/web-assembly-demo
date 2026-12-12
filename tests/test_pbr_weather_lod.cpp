/**
 * @file test_pbr_weather_lod.cpp
 * @brief Unit tests for POM, AO, Tonemapping, Transmission, Weather, Day/Night, and Multi-Level LOD.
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
