/**
 * @file ShaderManager.cpp
 * @brief Implementation of modular WGSL shader `#embed` storage, `#include` preprocessor, and hot-reload tracker.
 */
#include "gpu/ShaderManager.hpp"
#include "core/Log.hpp"
#include "rhi/Device.hpp"
#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <ranges>
#include <sstream>
#include <unordered_set>

namespace bgl::gpu {

namespace {

#if defined(__has_embed)
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wc++26-extensions"
#endif

constexpr char kEmbCommonUniforms[] = {
#embed "shaders/common/uniforms.wgsl"
};
constexpr char kEmbCommonGgxSample[] = {
#embed "shaders/common/ggx_sample.wgsl"
};
constexpr char kEmbCommonWeather[] = {
#embed "shaders/common/weather.wgsl"
};
constexpr char kEmbCommonGpuBounds[] = {
#embed "shaders/common/gpu_bounds.wgsl"
};
constexpr char kEmbCommonRtTraversal[] = {
#embed "shaders/common/rt_traversal.wgsl"
};
constexpr char kEmbCommonRtReflectionsCore[] = {
#embed "shaders/common/rt_reflections_core.wgsl"
};
constexpr char kEmbCommonRtPathtraceCore[] = {
#embed "shaders/common/rt_pathtrace_core.wgsl"
};
constexpr char kEmbBrdfLut[] = {
#embed "shaders/brdf_lut.wgsl"
};
constexpr char kEmbGgxPrefilter[] = {
#embed "shaders/ggx_prefilter.wgsl"
};
constexpr char kEmbTonemap[] = {
#embed "shaders/tonemap.wgsl"
};
constexpr char kEmbShadow[] = {
#embed "shaders/shadow.wgsl"
};
constexpr char kEmbPbr[] = {
#embed "shaders/pbr.wgsl"
};
constexpr char kEmbAabb[] = {
#embed "shaders/aabb.wgsl"
};
constexpr char kEmbWireframe[] = {
#embed "shaders/wireframe.wgsl"
};
constexpr char kEmbMipGen[] = {
#embed "shaders/mipgen.wgsl"
};
constexpr char kEmbSkybox[] = {
#embed "shaders/skybox.wgsl"
};
constexpr char kEmbGpuCull[] = {
#embed "shaders/gpu_cull.wgsl"
};
constexpr char kEmbGpuRayPick[] = {
#embed "shaders/gpu_ray_pick.wgsl"
};
constexpr char kEmbDepthLinearize[] = {
#embed "shaders/depth_linearize.wgsl"
};
constexpr char kEmbDepthLinearize1x[] = {
#embed "shaders/depth_linearize_1x.wgsl"
};
constexpr char kEmbGtao[] = {
#embed "shaders/gtao.wgsl"
};
constexpr char kEmbGtaoBlur[] = {
#embed "shaders/gtao_blur.wgsl"
};
constexpr char kEmbBloom[] = {
#embed "shaders/bloom.wgsl"
};
constexpr char kEmbAutoExposure[] = {
#embed "shaders/auto_exposure.wgsl"
};
constexpr char kEmbFxaa[] = {
#embed "shaders/fxaa.wgsl"
};
constexpr char kEmbOutline[] = {
#embed "shaders/outline.wgsl"
};
constexpr char kEmbOutlineComp[] = {
#embed "shaders/outline_comp.wgsl"
};
constexpr char kEmbSprite[] = {
#embed "shaders/sprite.wgsl"
};
constexpr char kEmbRtGbuffer[] = {
#embed "shaders/rt_gbuffer.wgsl"
};
constexpr char kEmbRtShadows[] = {
#embed "shaders/rt_shadows.wgsl"
};
constexpr char kEmbRtAo[] = {
#embed "shaders/rt_ao.wgsl"
};
constexpr char kEmbRtReflections[] = {
#embed "shaders/rt_reflections.wgsl"
};
constexpr char kEmbRtReflectionsBindless[] = {
#embed "shaders/rt_reflections_bindless.wgsl"
};
constexpr char kEmbRtDenoise[] = {
#embed "shaders/rt_denoise.wgsl"
};
constexpr char kEmbRtDenoiseHdr[] = {
#embed "shaders/rt_denoise_hdr.wgsl"
};
constexpr char kEmbRtComposite[] = {
#embed "shaders/rt_composite.wgsl"
};
constexpr char kEmbRtPathtrace[] = {
#embed "shaders/rt_pathtrace.wgsl"
};
constexpr char kEmbRtPathtraceBindless[] = {
#embed "shaders/rt_pathtrace_bindless.wgsl"
};

#if __has_embed("shaders/spirv/pbr.spv")
alignas(uint32_t) constexpr unsigned char kEmbSpvBrdfLut[] = {
#embed "shaders/spirv/brdf_lut.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvGgxPrefilter[] = {
#embed "shaders/spirv/ggx_prefilter.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvTonemap[] = {
#embed "shaders/spirv/tonemap.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvShadow[] = {
#embed "shaders/spirv/shadow.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvPbr[] = {
#embed "shaders/spirv/pbr.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvAabb[] = {
#embed "shaders/spirv/aabb.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvWireframe[] = {
#embed "shaders/spirv/wireframe.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvMipGen[] = {
#embed "shaders/spirv/mipgen.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvSkybox[] = {
#embed "shaders/spirv/skybox.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvGpuCull[] = {
#embed "shaders/spirv/gpu_cull.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvGpuRayPick[] = {
#embed "shaders/spirv/gpu_ray_pick.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvDepthLinearize[] = {
#embed "shaders/spirv/depth_linearize.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvDepthLinearize1x[] = {
#embed "shaders/spirv/depth_linearize_1x.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvGtao[] = {
#embed "shaders/spirv/gtao.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvGtaoBlur[] = {
#embed "shaders/spirv/gtao_blur.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvBloom[] = {
#embed "shaders/spirv/bloom.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvAutoExposure[] = {
#embed "shaders/spirv/auto_exposure.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvFxaa[] = {
#embed "shaders/spirv/fxaa.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvOutline[] = {
#embed "shaders/spirv/outline.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvOutlineComp[] = {
#embed "shaders/spirv/outline_comp.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvSprite[] = {
#embed "shaders/spirv/sprite.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvRtGbuffer[] = {
#embed "shaders/spirv/rt_gbuffer.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvRtShadows[] = {
#embed "shaders/spirv/rt_shadows.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvRtAo[] = {
#embed "shaders/spirv/rt_ao.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvRtReflections[] = {
#embed "shaders/spirv/rt_reflections.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvRtReflectionsBindless[] = {
#embed "shaders/spirv/rt_reflections_bindless.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvRtDenoise[] = {
#embed "shaders/spirv/rt_denoise.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvRtDenoiseHdr[] = {
#embed "shaders/spirv/rt_denoise_hdr.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvRtComposite[] = {
#embed "shaders/spirv/rt_composite.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvRtPathtrace[] = {
#embed "shaders/spirv/rt_pathtrace.spv"
};
alignas(uint32_t) constexpr unsigned char kEmbSpvRtPathtraceBindless[] = {
#embed "shaders/spirv/rt_pathtrace_bindless.spv"
};
#define BGL_GPU_SPIRV_EMBEDDED 1
#endif

#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

struct EmbeddedEntry {
    std::string_view path;
    std::string_view bytes;
};

constexpr std::array<EmbeddedEntry, 38> kEmbeddedShaders{{
    {"common/uniforms.wgsl", {kEmbCommonUniforms, sizeof(kEmbCommonUniforms)}},
    {"common/ggx_sample.wgsl", {kEmbCommonGgxSample, sizeof(kEmbCommonGgxSample)}},
    {"common/weather.wgsl", {kEmbCommonWeather, sizeof(kEmbCommonWeather)}},
    {"common/gpu_bounds.wgsl", {kEmbCommonGpuBounds, sizeof(kEmbCommonGpuBounds)}},
    {"common/rt_traversal.wgsl", {kEmbCommonRtTraversal, sizeof(kEmbCommonRtTraversal)}},
    {"common/rt_reflections_core.wgsl", {kEmbCommonRtReflectionsCore, sizeof(kEmbCommonRtReflectionsCore)}},
    {"common/rt_pathtrace_core.wgsl", {kEmbCommonRtPathtraceCore, sizeof(kEmbCommonRtPathtraceCore)}},
    {"brdf_lut.wgsl", {kEmbBrdfLut, sizeof(kEmbBrdfLut)}},
    {"ggx_prefilter.wgsl", {kEmbGgxPrefilter, sizeof(kEmbGgxPrefilter)}},
    {"tonemap.wgsl", {kEmbTonemap, sizeof(kEmbTonemap)}},
    {"shadow.wgsl", {kEmbShadow, sizeof(kEmbShadow)}},
    {"pbr.wgsl", {kEmbPbr, sizeof(kEmbPbr)}},
    {"aabb.wgsl", {kEmbAabb, sizeof(kEmbAabb)}},
    {"wireframe.wgsl", {kEmbWireframe, sizeof(kEmbWireframe)}},
    {"mipgen.wgsl", {kEmbMipGen, sizeof(kEmbMipGen)}},
    {"skybox.wgsl", {kEmbSkybox, sizeof(kEmbSkybox)}},
    {"gpu_cull.wgsl", {kEmbGpuCull, sizeof(kEmbGpuCull)}},
    {"gpu_ray_pick.wgsl", {kEmbGpuRayPick, sizeof(kEmbGpuRayPick)}},
    {"depth_linearize.wgsl", {kEmbDepthLinearize, sizeof(kEmbDepthLinearize)}},
    {"depth_linearize_1x.wgsl", {kEmbDepthLinearize1x, sizeof(kEmbDepthLinearize1x)}},
    {"gtao.wgsl", {kEmbGtao, sizeof(kEmbGtao)}},
    {"gtao_blur.wgsl", {kEmbGtaoBlur, sizeof(kEmbGtaoBlur)}},
    {"bloom.wgsl", {kEmbBloom, sizeof(kEmbBloom)}},
    {"auto_exposure.wgsl", {kEmbAutoExposure, sizeof(kEmbAutoExposure)}},
    {"fxaa.wgsl", {kEmbFxaa, sizeof(kEmbFxaa)}},
    {"outline.wgsl", {kEmbOutline, sizeof(kEmbOutline)}},
    {"outline_comp.wgsl", {kEmbOutlineComp, sizeof(kEmbOutlineComp)}},
    {"sprite.wgsl", {kEmbSprite, sizeof(kEmbSprite)}},
    {"rt_gbuffer.wgsl", {kEmbRtGbuffer, sizeof(kEmbRtGbuffer)}},
    {"rt_shadows.wgsl", {kEmbRtShadows, sizeof(kEmbRtShadows)}},
    {"rt_ao.wgsl", {kEmbRtAo, sizeof(kEmbRtAo)}},
    {"rt_reflections.wgsl", {kEmbRtReflections, sizeof(kEmbRtReflections)}},
    {"rt_reflections_bindless.wgsl", {kEmbRtReflectionsBindless, sizeof(kEmbRtReflectionsBindless)}},
    {"rt_denoise.wgsl", {kEmbRtDenoise, sizeof(kEmbRtDenoise)}},
    {"rt_denoise_hdr.wgsl", {kEmbRtDenoiseHdr, sizeof(kEmbRtDenoiseHdr)}},
    {"rt_composite.wgsl", {kEmbRtComposite, sizeof(kEmbRtComposite)}},
    {"rt_pathtrace.wgsl", {kEmbRtPathtrace, sizeof(kEmbRtPathtrace)}},
    {"rt_pathtrace_bindless.wgsl", {kEmbRtPathtraceBindless, sizeof(kEmbRtPathtraceBindless)}},
}};

#if defined(BGL_GPU_SPIRV_EMBEDDED)
struct EmbeddedSpirvEntry {
    std::string_view path;
    const unsigned char* bytes;
    size_t byteSize;
};

constexpr std::array<EmbeddedSpirvEntry, 31> kEmbeddedSpirvShaders{{
    {"brdf_lut.wgsl", kEmbSpvBrdfLut, sizeof(kEmbSpvBrdfLut)},
    {"ggx_prefilter.wgsl", kEmbSpvGgxPrefilter, sizeof(kEmbSpvGgxPrefilter)},
    {"tonemap.wgsl", kEmbSpvTonemap, sizeof(kEmbSpvTonemap)},
    {"shadow.wgsl", kEmbSpvShadow, sizeof(kEmbSpvShadow)},
    {"pbr.wgsl", kEmbSpvPbr, sizeof(kEmbSpvPbr)},
    {"aabb.wgsl", kEmbSpvAabb, sizeof(kEmbSpvAabb)},
    {"wireframe.wgsl", kEmbSpvWireframe, sizeof(kEmbSpvWireframe)},
    {"mipgen.wgsl", kEmbSpvMipGen, sizeof(kEmbSpvMipGen)},
    {"skybox.wgsl", kEmbSpvSkybox, sizeof(kEmbSpvSkybox)},
    {"gpu_cull.wgsl", kEmbSpvGpuCull, sizeof(kEmbSpvGpuCull)},
    {"gpu_ray_pick.wgsl", kEmbSpvGpuRayPick, sizeof(kEmbSpvGpuRayPick)},
    {"depth_linearize.wgsl", kEmbSpvDepthLinearize, sizeof(kEmbSpvDepthLinearize)},
    {"depth_linearize_1x.wgsl", kEmbSpvDepthLinearize1x, sizeof(kEmbSpvDepthLinearize1x)},
    {"gtao.wgsl", kEmbSpvGtao, sizeof(kEmbSpvGtao)},
    {"gtao_blur.wgsl", kEmbSpvGtaoBlur, sizeof(kEmbSpvGtaoBlur)},
    {"bloom.wgsl", kEmbSpvBloom, sizeof(kEmbSpvBloom)},
    {"auto_exposure.wgsl", kEmbSpvAutoExposure, sizeof(kEmbSpvAutoExposure)},
    {"fxaa.wgsl", kEmbSpvFxaa, sizeof(kEmbSpvFxaa)},
    {"outline.wgsl", kEmbSpvOutline, sizeof(kEmbSpvOutline)},
    {"outline_comp.wgsl", kEmbSpvOutlineComp, sizeof(kEmbSpvOutlineComp)},
    {"sprite.wgsl", kEmbSpvSprite, sizeof(kEmbSpvSprite)},
    {"rt_gbuffer.wgsl", kEmbSpvRtGbuffer, sizeof(kEmbSpvRtGbuffer)},
    {"rt_shadows.wgsl", kEmbSpvRtShadows, sizeof(kEmbSpvRtShadows)},
    {"rt_ao.wgsl", kEmbSpvRtAo, sizeof(kEmbSpvRtAo)},
    {"rt_reflections.wgsl", kEmbSpvRtReflections, sizeof(kEmbSpvRtReflections)},
    {"rt_reflections_bindless.wgsl", kEmbSpvRtReflectionsBindless, sizeof(kEmbSpvRtReflectionsBindless)},
    {"rt_denoise.wgsl", kEmbSpvRtDenoise, sizeof(kEmbSpvRtDenoise)},
    {"rt_denoise_hdr.wgsl", kEmbSpvRtDenoiseHdr, sizeof(kEmbSpvRtDenoiseHdr)},
    {"rt_composite.wgsl", kEmbSpvRtComposite, sizeof(kEmbSpvRtComposite)},
    {"rt_pathtrace.wgsl", kEmbSpvRtPathtrace, sizeof(kEmbSpvRtPathtrace)},
    {"rt_pathtrace_bindless.wgsl", kEmbSpvRtPathtraceBindless, sizeof(kEmbSpvRtPathtraceBindless)},
}};
#endif
#endif

[[nodiscard]] std::string TrimView(std::string_view sv) {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r')) {
        sv.remove_suffix(1);
    }
    return std::string{sv};
}

[[nodiscard]] std::string NormalizeVirtualPath(std::string_view path) {
    std::filesystem::path p{path};
    std::string norm{p.lexically_normal().generic_string()};
    while (norm.starts_with("./")) {
        norm.erase(0, 2);
    }
    return norm;
}

} // namespace

ShaderManager::ShaderManager() : shaderDir_{DetectDefaultShaderDirectory()} {}

ShaderManager& ShaderManager::Instance() {
    static ShaderManager instance{};
    return instance;
}

std::string_view ShaderManager::GetEmbeddedRaw(std::string_view virtualPath) noexcept {
#if defined(__has_embed)
    const std::string norm{NormalizeVirtualPath(virtualPath)};
    for (const auto& entry : kEmbeddedShaders) {
        if (entry.path == norm) {
            return entry.bytes;
        }
    }
#else
    (void)virtualPath;
#endif
    return {};
}

std::span<const uint32_t> ShaderManager::GetEmbeddedSpirv(std::string_view virtualPath) noexcept {
#if defined(__has_embed) && defined(BGL_GPU_SPIRV_EMBEDDED)
    const std::string norm{NormalizeVirtualPath(virtualPath)};
    for (const auto& entry : kEmbeddedSpirvShaders) {
        if (entry.path == norm) {
            return std::span<const uint32_t>{reinterpret_cast<const uint32_t*>(entry.bytes),
                                             entry.byteSize / sizeof(uint32_t)};
        }
    }
#else
    (void)virtualPath;
#endif
    return {};
}

std::string_view ShaderManager::GetEmbeddedPreprocessed(std::string_view virtualPath) {
    static std::mutex cacheMutex{};
    static std::unordered_map<std::string, std::string> cache{};

    const std::string norm{NormalizeVirtualPath(virtualPath)};
    std::lock_guard lock{cacheMutex};
    if (const auto it{cache.find(norm)}; it != cache.end()) {
        return it->second;
    }

    auto res = PreprocessWithLookup(norm, [](std::string_view p) -> core::Result<std::string> {
        const std::string_view raw{GetEmbeddedRaw(p)};
        if (raw.empty()) {
            return std::unexpected("Embedded WGSL shader not found: " + std::string{p});
        }
        return std::string{raw};
    });
    if (!res) {
        BGL_LOG_ERROR("Failed to preprocess embedded WGSL shader '{}': {}", norm, res.error());
        return {};
    }
    auto [insertedIt, ok] = cache.emplace(norm, std::move(res->code));
    (void)ok;
    return insertedIt->second;
}

std::filesystem::path ShaderManager::DetectDefaultShaderDirectory() const {
#if defined(BGL_PLATFORM_NATIVE)
    static constexpr std::array<std::string_view, 4> kCandidates{
        "src/gpu/shaders",
        "../src/gpu/shaders",
        "../../src/gpu/shaders",
        "shaders",
    };
    std::error_code ec;
    for (std::string_view candidate : kCandidates) {
        std::filesystem::path p{candidate};
        if (std::filesystem::exists(p / "pbr.wgsl", ec) && std::filesystem::is_directory(p, ec)) {
            return p;
        }
    }
#endif
    return {};
}

void ShaderManager::SetShaderDirectory(std::filesystem::path dir) {
    std::lock_guard lock{mutex_};
    shaderDir_ = std::move(dir);
    trackedEntries_.clear();
}

std::filesystem::path ShaderManager::GetShaderDirectory() const {
    std::lock_guard lock{mutex_};
    return shaderDir_;
}

std::string ShaderManager::ResolveIncludePath(std::string_view includingVirtualPath, std::string_view includeTarget) {
    std::string targetNorm{NormalizeVirtualPath(includeTarget)};
    // First prefer path relative to the directory of `includingVirtualPath` if target has ".." or "./" or isn't rooted
    const std::filesystem::path baseDir{std::filesystem::path{includingVirtualPath}.parent_path()};
    if (!baseDir.empty() && !targetNorm.starts_with(baseDir.generic_string() + "/")) {
        const std::string relCandidate{NormalizeVirtualPath((baseDir / includeTarget).generic_string())};
        if (!relCandidate.starts_with("..") && !relCandidate.starts_with('/')) {
            if (!GetEmbeddedRaw(relCandidate).empty() || targetNorm.starts_with("..")) {
                return relCandidate;
            }
        }
    }
    return targetNorm;
}

core::Result<std::string> ShaderManager::ReadSourceFile(std::string_view virtualPath) const {
    if (virtualPath.empty()) {
        return std::unexpected("Invalid empty WGSL shader path");
    }
    const std::filesystem::path rawPath{virtualPath};
    const std::string norm{NormalizeVirtualPath(virtualPath)};
    if (norm.empty() || rawPath.is_absolute() || std::filesystem::path{norm}.is_absolute() || norm.starts_with('/') ||
        norm.starts_with("..")) {
        return std::unexpected("Invalid WGSL shader path traversal outside shader root: " + norm);
    }

    std::filesystem::path dirCopy{};
    {
        std::lock_guard lock{mutex_};
        dirCopy = shaderDir_;
    }

#if defined(BGL_PLATFORM_NATIVE)
    if (!dirCopy.empty()) {
        std::error_code ec;
        const std::filesystem::path fullPath{dirCopy / norm};
        if (!std::filesystem::is_symlink(fullPath, ec)) {
            const std::filesystem::path canonRoot{std::filesystem::weakly_canonical(dirCopy, ec)};
            const std::filesystem::path canonFull{std::filesystem::weakly_canonical(fullPath, ec)};
            const std::filesystem::path rel{canonFull.lexically_relative(canonRoot)};
            if (!ec && !rel.empty() && rel != "." && *rel.begin() != ".." && !rel.is_absolute() &&
                std::filesystem::is_regular_file(canonFull, ec)) {
                constexpr uintmax_t kMaxShaderFileBytes{2u * 1024u * 1024u};
                const uintmax_t fileSize{std::filesystem::file_size(canonFull, ec)};
                if (!ec && fileSize <= kMaxShaderFileBytes) {
                    std::ifstream ifs{canonFull, std::ios::binary};
                    if (ifs) {
                        std::ostringstream ss;
                        ss << ifs.rdbuf();
                        return ss.str();
                    }
                }
            }
        }
    }
#endif

    const std::string_view embedded{GetEmbeddedRaw(norm)};
    if (!embedded.empty()) {
        return std::string{embedded};
    }
    return std::unexpected("WGSL shader source not found on disk or in #embed bundle: " + norm);
}

core::Result<PreprocessedShader> ShaderManager::PreprocessWithLookup(std::string_view entryVirtualPath,
                                                                     const SourceLookupFn& lookup, size_t maxDepth) {
    PreprocessedShader result{};
    std::unordered_set<std::string> pragmaOnceSet{};
    std::vector<std::string> activeStack{};
    std::unordered_set<std::string> recordedDeps{};
    std::unordered_map<std::string, std::string> sourceCache{};
    constexpr size_t kMaxTotalIncludes{256u};
    constexpr size_t kMaxPreprocessedBytes{4u * 1024u * 1024u};
    size_t includeExpansions{0u};

    auto cachedLookup = [&](const std::string& path) -> core::Result<std::string_view> {
        if (auto it{sourceCache.find(path)}; it != sourceCache.end()) {
            return std::string_view{it->second};
        }
        auto res{lookup(path)};
        if (!res) {
            return std::unexpected(res.error());
        }
        auto [insertedIt, _] = sourceCache.emplace(path, std::move(*res));
        return std::string_view{insertedIt->second};
    };

    auto processFile = [&](auto& self, std::string_view currentPath, size_t depth) -> core::Result<void> {
        if (++includeExpansions > kMaxTotalIncludes || result.code.size() > kMaxPreprocessedBytes) {
            return std::unexpected("WGSL #include expansion or size budget exceeded at " + std::string{currentPath});
        }
        if (depth > maxDepth) {
            return std::unexpected("WGSL #include recursion depth exceeded (" + std::to_string(maxDepth) + ") at " +
                                   std::string{currentPath});
        }

        const std::string normPath{NormalizeVirtualPath(currentPath)};
        if (std::ranges::find(activeStack, normPath) != activeStack.end()) {
            return std::unexpected("Circular WGSL #include detected: " + normPath);
        }
        if (pragmaOnceSet.contains(normPath)) {
            return {};
        }

        auto srcRes{cachedLookup(normPath)};
        if (!srcRes) {
            return std::unexpected(srcRes.error());
        }

        if (recordedDeps.insert(normPath).second) {
            result.dependencyVirtualPaths.push_back(normPath);
        }

        activeStack.push_back(normPath);

        std::string_view remaining{*srcRes};
        while (!remaining.empty()) {
            const size_t nlPos{remaining.find('\n')};
            std::string_view line{nlPos == std::string_view::npos ? remaining : remaining.substr(0, nlPos)};
            if (!line.empty() && line.back() == '\r') {
                line.remove_suffix(1);
            }
            remaining = (nlPos == std::string_view::npos) ? std::string_view{} : remaining.substr(nlPos + 1);

            const std::string trimmed{TrimView(line)};
            if (trimmed == "#pragma once") {
                pragmaOnceSet.insert(normPath);
                continue;
            }

            if (trimmed.starts_with("#include")) {
                std::string_view rest{std::string_view{trimmed}.substr(8)};
                const std::string arg{TrimView(rest)};
                if (arg.size() < 3 || arg.front() != '"' || arg.back() != '"') {
                    activeStack.pop_back();
                    return std::unexpected(
                        std::format("Malformed WGSL #include directive in '{}': {}", normPath, trimmed));
                }
                const std::string target{arg.substr(1, arg.size() - 2)};
                std::string resolved{ResolveIncludePath(normPath, target)};
                // If relative resolution fails when in a subdirectory, fall back to shader root using cachedLookup.
                if (resolved.find('/') != std::string::npos && !cachedLookup(resolved).has_value()) {
                    std::string rootCandidate{NormalizeVirtualPath(target)};
                    if (cachedLookup(rootCandidate).has_value()) {
                        resolved = std::move(rootCandidate);
                    }
                }
                if (auto subRes{self(self, resolved, depth + 1)}; !subRes) {
                    activeStack.pop_back();
                    return std::unexpected(subRes.error());
                }
                result.code.push_back('\n');
                continue;
            }

            if (result.code.size() + line.size() + 1u > kMaxPreprocessedBytes) {
                activeStack.pop_back();
                return std::unexpected("Preprocessed WGSL shader source exceeded 4 MiB limit");
            }
            result.code.append(line);
            result.code.push_back('\n');
        }

        activeStack.pop_back();
        return {};
    };

    if (auto res{processFile(processFile, entryVirtualPath, 0)}; !res) {
        return std::unexpected(res.error());
    }
    return result;
}

core::Result<PreprocessedShader> ShaderManager::Preprocess(std::string_view virtualPath) const {
    return PreprocessWithLookup(virtualPath, [this](std::string_view path) { return this->ReadSourceFile(path); });
}

core::Result<std::string> ShaderManager::LoadShader(std::string_view virtualPath) {
    const std::string normEntry{NormalizeVirtualPath(virtualPath)};
    auto res{Preprocess(normEntry)};
    if (!res) {
        return std::unexpected(res.error());
    }

    std::lock_guard lock{mutex_};
    std::vector<TrackedDep> deps{};
    if (!shaderDir_.empty()) {
        std::error_code ec;
        deps.reserve(res->dependencyVirtualPaths.size());
        for (const auto& depVirtual : res->dependencyVirtualPaths) {
            TrackedDep td{};
            td.diskPath = shaderDir_ / depVirtual;
            td.existedOnDisk =
                std::filesystem::exists(td.diskPath, ec) && std::filesystem::is_regular_file(td.diskPath, ec);
            if (td.existedOnDisk) {
                td.lastWriteTime = std::filesystem::last_write_time(td.diskPath, ec);
            }
            deps.push_back(std::move(td));
        }
    }
    trackedEntries_[normEntry] = std::move(deps);
    return std::move(res->code);
}

core::Result<ShaderModuleHandle> ShaderManager::LoadAndCompile(rhi::Device* device, std::string_view virtualPath,
                                                               std::string_view label, bool validateScope) {
    auto codeRes{LoadShader(virtualPath)};
    if (!codeRes) {
        return std::unexpected(codeRes.error());
    }
    const std::string_view embeddedPre{GetEmbeddedPreprocessed(virtualPath)};
    const bool matchesEmbedded = !embeddedPre.empty() && (*codeRes == embeddedPre);
    const std::span<const uint32_t> spirv =
        matchesEmbedded ? GetEmbeddedSpirv(virtualPath) : std::span<const uint32_t>{};
    return CompileShaderModule(device, *codeRes, spirv, label, validateScope);
}

core::Result<ShaderModuleHandle> ShaderManager::CompileShaderModule(rhi::Device* device, std::string_view wgslCode,
                                                                    std::span<const uint32_t> spirvCode,
                                                                    std::string_view label, bool validateScope) {
    if (!device || !device->IsValid()) {
        return std::unexpected("Cannot compile shader module on invalid rhi::Device");
    }
    if (wgslCode.empty() && spirvCode.empty()) {
        return std::unexpected("Cannot compile empty shader source for '" + std::string{label} + "'");
    }
    return device->CreateShader({
        .label = label,
        .wgsl = wgslCode,
        .spirv = spirvCode,
        .validate = validateScope,
    });
}

std::vector<std::string> ShaderManager::PollModifiedShaders() {
    std::vector<std::string> modified{};
#if defined(BGL_PLATFORM_NATIVE)
    std::lock_guard lock{mutex_};
    if (shaderDir_.empty()) {
        return modified;
    }

    std::error_code ec;
    for (auto& [entryName, deps] : trackedEntries_) {
        bool changed{false};
        for (auto& dep : deps) {
            const bool nowExists =
                std::filesystem::exists(dep.diskPath, ec) && std::filesystem::is_regular_file(dep.diskPath, ec);
            if (nowExists != dep.existedOnDisk) {
                dep.existedOnDisk = nowExists;
                if (nowExists) {
                    dep.lastWriteTime = std::filesystem::last_write_time(dep.diskPath, ec);
                }
                changed = true;
            } else if (nowExists) {
                const auto currentTime{std::filesystem::last_write_time(dep.diskPath, ec)};
                if (!ec && currentTime != dep.lastWriteTime) {
                    dep.lastWriteTime = currentTime;
                    changed = true;
                }
            }
        }
        if (changed) {
            modified.push_back(entryName);
        }
    }
#endif
    return modified;
}

} // namespace bgl::gpu
