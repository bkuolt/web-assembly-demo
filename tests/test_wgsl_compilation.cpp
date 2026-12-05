#include "gpu/ShaderManager.hpp"
#include "helpers/GpuReadbackTestHelper.hpp"
#include "rhi/Device.hpp"
#include <filesystem>
#include <gtest/gtest.h>
#include <string>
#include <vector>

namespace {

#ifndef BGL_SOURCE_DIR
#define BGL_SOURCE_DIR "."
#endif

TEST(WgslCompilationTest, AllProjectShadersCompileWithWebGpuValidation) {
    auto devRes{bgl::tests::CreateHeadlessTestDevice(bgl::rhi::BackendType::WebGpu, true)};
    ASSERT_TRUE(devRes.has_value()) << devRes.error();
    bgl::rhi::Device dev{std::move(*devRes)};

    const std::filesystem::path gpuShaderDir{std::filesystem::path(BGL_SOURCE_DIR) / "src/gpu/shaders"};
    ASSERT_TRUE(std::filesystem::exists(gpuShaderDir));

    bgl::gpu::ShaderManager mgr;
    mgr.SetShaderDirectory(gpuShaderDir);

    std::vector<std::string> entryShaders;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(gpuShaderDir)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".wgsl") {
            continue;
        }
        const auto rel{std::filesystem::relative(entry.path(), gpuShaderDir).generic_string()};
        if (rel.starts_with("common/")) {
            continue;
        }
        if (rel.find("_bindless") != std::string::npos && !dev.Capabilities().supportsBindlessTextures) {
            continue;
        }
        entryShaders.push_back(rel);
    }
    EXPECT_GE(entryShaders.size(), 25u);

    for (const auto& rel : entryShaders) {
        auto prep{mgr.Preprocess(rel)};
        ASSERT_TRUE(prep.has_value()) << "Preprocess failed for " << rel << ": " << prep.error();
        auto mod{dev.CreateShader({
            .label = rel,
            .wgsl = prep->code,
            .validate = true,
        })};
        EXPECT_TRUE(mod.has_value()) << "WGSL compile failed for " << rel << ": " << mod.error();
    }

    EXPECT_EQ(dev.GetUncapturedErrorCount(), 0u);
}

TEST(WgslCompilationTest, InvalidWgslIsRejectedByValidation) {
    auto devRes{bgl::tests::CreateHeadlessTestDevice(bgl::rhi::BackendType::WebGpu, true)};
    ASSERT_TRUE(devRes.has_value()) << devRes.error();
    bgl::rhi::Device dev{std::move(*devRes)};

    auto bad{dev.CreateShader({
        .label = "InvalidWgsl",
        .wgsl =
            "@fragment fn fs_main() -> @location(0) vec4<f32> { let x: non_existent_type = 1; return vec4<f32>(1.0); }",
        .validate = true,
    })};
    EXPECT_FALSE(bad.has_value());
}

} // namespace
