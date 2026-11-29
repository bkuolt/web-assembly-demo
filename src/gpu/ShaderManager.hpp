/**
 * @file ShaderManager.hpp
 * @brief Modular WGSL/SPIR-V shader loader, `#include`/`#pragma once` preprocessor, `#embed` fallback, and hot-reload
 * tracker.
 */
#ifndef BGL_GPU_SHADERMANAGER_HPP
#define BGL_GPU_SHADERMANAGER_HPP

#include "core/Types.hpp"
#include "gpu/Handle.hpp"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace bgl::rhi {
class Device;
} // namespace bgl::rhi

namespace bgl::gpu {

/**
 * @struct PreprocessedShader
 * @brief Result of expanding WGSL `#include` directives together with all resolved source dependencies.
 */
struct PreprocessedShader {
    std::string code{};
    std::vector<std::string> dependencyVirtualPaths{};
};

/**
 * @class ShaderManager
 * @brief Manages modular `.wgsl` & `.spv` shaders with C++23 `#embed` bundles and optional filesystem hot-reload on
 * native.
 */
class ShaderManager {
public:
    ShaderManager();

    [[nodiscard]] static ShaderManager& Instance();
    [[nodiscard]] static std::string_view GetEmbeddedRaw(std::string_view virtualPath) noexcept;
    [[nodiscard]] static std::span<const uint32_t> GetEmbeddedSpirv(std::string_view virtualPath) noexcept;
    [[nodiscard]] static std::string_view GetEmbeddedPreprocessed(std::string_view virtualPath);

    void SetShaderDirectory(std::filesystem::path dir);
    [[nodiscard]] std::filesystem::path GetShaderDirectory() const;

    [[nodiscard]] core::Result<PreprocessedShader> Preprocess(std::string_view virtualPath) const;
    [[nodiscard]] core::Result<std::string> LoadShader(std::string_view virtualPath);

    /**
     * @brief Loads, preprocesses, and compiles a dual WGSL + SPIR-V shader module cleanly on `device`.
     */
    [[nodiscard]] core::Result<ShaderModuleHandle> LoadAndCompile(rhi::Device* device, std::string_view virtualPath,
                                                                  std::string_view label, bool validateScope = false);

    /**
     * @brief Compiles WGSL and/or SPIR-V shader sources into an RHI shader module.
     */
    [[nodiscard]] static core::Result<ShaderModuleHandle>
    CompileShaderModule(rhi::Device* device, std::string_view wgslCode, std::span<const uint32_t> spirvCode,
                        std::string_view label, bool validateScope = false);

    [[nodiscard]] std::vector<std::string> PollModifiedShaders();

    [[nodiscard]] static std::string ResolveIncludePath(std::string_view includingVirtualPath,
                                                        std::string_view includeTarget);

    using SourceLookupFn = std::function<core::Result<std::string>(std::string_view resolvedVirtualPath)>;

    [[nodiscard]] static core::Result<PreprocessedShader>
    PreprocessWithLookup(std::string_view entryVirtualPath, const SourceLookupFn& lookup, size_t maxDepth = 16);

private:
    struct TrackedDep {
        std::filesystem::path diskPath{};
        bool existedOnDisk{false};
        std::filesystem::file_time_type lastWriteTime{};
    };

    [[nodiscard]] std::filesystem::path DetectDefaultShaderDirectory() const;
    [[nodiscard]] core::Result<std::string> ReadSourceFile(std::string_view virtualPath) const;

    mutable std::mutex mutex_{};
    std::filesystem::path shaderDir_{};
    std::unordered_map<std::string, std::vector<TrackedDep>> trackedEntries_{};
};

} // namespace bgl::gpu

#endif // BGL_GPU_SHADERMANAGER_HPP
