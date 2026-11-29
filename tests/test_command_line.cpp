/**
 * @file test_command_line.cpp
 * @brief Unit tests for command-line arguments parsing and default options.
 */
#include "viewer/CommandLine.hpp"
#include <array>
#include <gtest/gtest.h>
#include <span>

using namespace bgl::app;

TEST(CommandLineTest, DefaultOptions) {
    char* argv[] = {const_cast<char*>("bgl_viewer")};
    auto opt{CliOptions::Parse(1, argv)};

    EXPECT_FALSE(opt.showHelp);
    EXPECT_FALSE(opt.showVersion);
    EXPECT_FALSE(opt.listFormats);
    EXPECT_FALSE(opt.testCrash);
    EXPECT_EQ(opt.width, 1280u);
    EXPECT_EQ(opt.height, 720u);
    EXPECT_EQ(opt.logLevel, "info");
    EXPECT_TRUE(opt.enableSkybox);
    EXPECT_TRUE(opt.enableBoundingBoxes);
    EXPECT_FALSE(opt.enableQuadtreeBounds);
    EXPECT_TRUE(opt.enableDebugOverlay);
    EXPECT_TRUE(opt.enableBumpMapping);
    EXPECT_TRUE(opt.enableMipmapping);
    EXPECT_TRUE(opt.enableShadows);
    EXPECT_TRUE(opt.enableReflections);
}

TEST(CommandLineTest, HelpAndVersionFlags) {
    char* argvHelp[] = {const_cast<char*>("bgl_viewer"), const_cast<char*>("--help")};
    auto optHelp{CliOptions::Parse(2, argvHelp)};
    EXPECT_TRUE(optHelp.showHelp);

    char* argvVer[] = {const_cast<char*>("bgl_viewer"), const_cast<char*>("-v")};
    auto optVer{CliOptions::Parse(2, argvVer)};
    EXPECT_TRUE(optVer.showVersion);

    char* argvFmt[] = {const_cast<char*>("bgl_viewer"), const_cast<char*>("--formats")};
    auto optFmt{CliOptions::Parse(2, argvFmt)};
    EXPECT_TRUE(optFmt.listFormats);
}

TEST(CommandLineTest, CustomAssetAndResolution) {
    char* argv[] = {const_cast<char*>("bgl_viewer"), const_cast<char*>("-a"),   const_cast<char*>("models/scene.glb"),
                    const_cast<char*>("-w"),         const_cast<char*>("1920"), const_cast<char*>("-H"),
                    const_cast<char*>("1080"),       const_cast<char*>("-l"),   const_cast<char*>("debug")};
    auto opt{CliOptions::Parse(9, argv)};

    EXPECT_EQ(opt.assetPath, "models/scene.glb");
    EXPECT_EQ(opt.width, 1920u);
    EXPECT_EQ(opt.height, 1080u);
    EXPECT_EQ(opt.logLevel, "debug");

    const std::array<const char*, 2> urlArgs{
        "bgl_viewer",
        "https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Assets/main/Models/Box/glTF-Binary/Box.glb"};
    const auto urlOpt{CliOptions::Parse(std::span<const char* const>{urlArgs})};
    EXPECT_EQ(urlOpt.assetPath,
              "https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Assets/main/Models/Box/glTF-Binary/Box.glb");
}

TEST(CommandLineTest, FeatureToggles) {
    char* argv[] = {const_cast<char*>("bgl_viewer"),       const_cast<char*>("--no-skybox"),
                    const_cast<char*>("--no-bounds"),      const_cast<char*>("--quadtree"),
                    const_cast<char*>("--no-hud"),         const_cast<char*>("--no-bump"),
                    const_cast<char*>("--no-mipmaps"),     const_cast<char*>("--no-shadows"),
                    const_cast<char*>("--no-reflections"), const_cast<char*>("--no-ao")};
    auto opt{CliOptions::Parse(10, argv)};

    EXPECT_FALSE(opt.enableSkybox);
    EXPECT_FALSE(opt.enableBoundingBoxes);
    EXPECT_TRUE(opt.enableQuadtreeBounds);
    EXPECT_FALSE(opt.enableDebugOverlay);
    EXPECT_FALSE(opt.enableBumpMapping);
    EXPECT_FALSE(opt.enableMipmapping);
    EXPECT_FALSE(opt.enableShadows);
    EXPECT_FALSE(opt.enableReflections);
    EXPECT_FALSE(opt.enableAmbientOcclusion);

    const std::array<const char*, 11> argsReEnable{"bgl_viewer",    "--no-bump",    "--bump",    "--no-mipmaps",
                                                   "--mipmaps",     "--no-shadows", "--shadows", "--no-reflections",
                                                   "--reflections", "--no-ao",      "--ao"};
    auto optRe{CliOptions::Parse(std::span<const char* const>{argsReEnable})};
    EXPECT_TRUE(optRe.enableBumpMapping);
    EXPECT_TRUE(optRe.enableMipmapping);
    EXPECT_TRUE(optRe.enableShadows);
    EXPECT_TRUE(optRe.enableReflections);
    EXPECT_TRUE(optRe.enableAmbientOcclusion);
}

TEST(CommandLineTest, TestCrashSignalSelection) {
    char* argvSegv[] = {const_cast<char*>("bgl_viewer"), const_cast<char*>("--test-crash"), const_cast<char*>("segv")};
    auto optSegv{CliOptions::Parse(3, argvSegv)};
    EXPECT_TRUE(optSegv.testCrash);
    EXPECT_EQ(optSegv.testCrashSignal, 0);

    char* argvAbrt[] = {const_cast<char*>("bgl_viewer"), const_cast<char*>("--test-crash"), const_cast<char*>("abrt")};
    auto optAbrt{CliOptions::Parse(3, argvAbrt)};
    EXPECT_TRUE(optAbrt.testCrash);
    EXPECT_EQ(optAbrt.testCrashSignal, 1);

    char* argvFpe[] = {const_cast<char*>("bgl_viewer"), const_cast<char*>("--test-crash"), const_cast<char*>("fpe")};
    auto optFpe{CliOptions::Parse(3, argvFpe)};
    EXPECT_TRUE(optFpe.testCrash);
    EXPECT_EQ(optFpe.testCrashSignal, 2);
}

TEST(CommandLineTest, HeadlessOption) {
    const std::array<const char*, 2> args{"bgl_viewer", "--headless"};
    auto opt{CliOptions::Parse(std::span<const char* const>{args})};
    EXPECT_TRUE(opt.headless);
}

TEST(CommandLineTest, AdditionalFlagsAndHelpOutput) {
    const std::array<const char*, 4> args{"bgl_viewer", "--no-occlusion", "--quadtree", "--no-bounds"};
    auto opt{CliOptions::Parse(std::span<const char* const>{args})};
    EXPECT_FALSE(opt.enableOcclusionCulling);
    EXPECT_TRUE(opt.enableQuadtreeBounds);
    EXPECT_FALSE(opt.enableBoundingBoxes);

    // Verify PrintHelp and PrintVersion execute cleanly
    CliOptions::PrintHelp("bgl_viewer");
    CliOptions::PrintVersion();
    SUCCEED();
}

TEST(CommandLineTest, MissingFlagValueSafety) {
    // Flag -a, -w, -H, -l at the very end of argv with no accompanying value
    const std::array<const char*, 2> argsMissingVal{"bgl_viewer", "-a"};
    auto opt{CliOptions::Parse(std::span<const char* const>{argsMissingVal})};
    // Must parse safely without crashing or out-of-bounds memory access
    EXPECT_EQ(opt.width, 1280u);
    EXPECT_EQ(opt.height, 720u);

    const std::array<const char*, 2> argsMissingWidth{"bgl_viewer", "-w"};
    auto optW{CliOptions::Parse(std::span<const char* const>{argsMissingWidth})};
    EXPECT_EQ(optW.width, 1280u);
}

TEST(CommandLineTest, InvalidNumericValuesFallbacks) {
    const std::array<const char*, 5> invalidArgs{"bgl_viewer", "-w", "not_a_number", "-H", "invalid_height"};
    auto opt{CliOptions::Parse(std::span<const char* const>{invalidArgs})};
    // Invalid integer parses must retain default values
    EXPECT_EQ(opt.width, 1280u);
    EXPECT_EQ(opt.height, 720u);
}

TEST(CommandLineTest, FullFeatureFlagToggleRoundtrips) {
    const std::array<const char*, 9> disableArgs{"bgl_viewer",       "--no-occlusion", "--no-ao",
                                                 "--no-reflections", "--no-shadows",   "--no-mipmaps",
                                                 "--no-bump",        "--no-hud",       "--no-bounds"};
    auto optDisabled{CliOptions::Parse(std::span<const char* const>{disableArgs})};
    EXPECT_FALSE(optDisabled.enableOcclusionCulling);
    EXPECT_FALSE(optDisabled.enableAmbientOcclusion);
    EXPECT_FALSE(optDisabled.enableReflections);
    EXPECT_FALSE(optDisabled.enableShadows);
    EXPECT_FALSE(optDisabled.enableMipmapping);
    EXPECT_FALSE(optDisabled.enableBumpMapping);
    EXPECT_FALSE(optDisabled.enableDebugOverlay);
    EXPECT_FALSE(optDisabled.enableBoundingBoxes);

    // Re-enable in reverse order
    const std::array<const char*, 9> enableArgs{"bgl_viewer", "--occlusion", "--ao",  "--reflections", "--shadows",
                                                "--mipmaps",  "--bump",      "--hud", "--bounds"};
    auto optEnabled{CliOptions::Parse(std::span<const char* const>{enableArgs})};
    EXPECT_TRUE(optEnabled.enableOcclusionCulling);
    EXPECT_TRUE(optEnabled.enableAmbientOcclusion);
    EXPECT_TRUE(optEnabled.enableReflections);
    EXPECT_TRUE(optEnabled.enableShadows);
    EXPECT_TRUE(optEnabled.enableMipmapping);
    EXPECT_TRUE(optEnabled.enableBumpMapping);
    EXPECT_TRUE(optEnabled.enableDebugOverlay);
    EXPECT_TRUE(optEnabled.enableBoundingBoxes);
}

TEST(CommandLineTest, PositionalAssetPathOnly) {
    const std::array<const char*, 2> args{"bgl_viewer", "assets/Sponza.glb"};
    auto opt{CliOptions::Parse(std::span<const char* const>{args})};
    EXPECT_EQ(opt.assetPath, "assets/Sponza.glb");
}

TEST(CommandLineTest, MissingValueAtEndOfArguments) {
    // Flag expecting value given as trailing argument
    const std::array<const char*, 2> argsW{"bgl_viewer", "-w"};
    EXPECT_NO_THROW({
        auto opt{CliOptions::Parse(std::span<const char* const>{argsW})};
        EXPECT_EQ(opt.width, 1280u); // Preserves default
    });

    const std::array<const char*, 2> argsH{"bgl_viewer", "-H"};
    EXPECT_NO_THROW({
        auto opt{CliOptions::Parse(std::span<const char* const>{argsH})};
        EXPECT_EQ(opt.height, 720u); // Preserves default
    });

    const std::array<const char*, 2> argsAsset{"bgl_viewer", "-a"};
    EXPECT_NO_THROW({
        auto opt{CliOptions::Parse(std::span<const char* const>{argsAsset})};
        EXPECT_TRUE(opt.assetPath.empty());
    });
}

TEST(CommandLineTest, WindowSizeBoundaryValues) {
    const std::array<const char*, 5> args4K{"bgl_viewer", "-w", "3840", "-H", "2160"};
    auto opt4K{CliOptions::Parse(std::span<const char* const>{args4K})};
    EXPECT_EQ(opt4K.width, 3840u);
    EXPECT_EQ(opt4K.height, 2160u);

    const std::array<const char*, 5> argsSmall{"bgl_viewer", "-w", "320", "-H", "240"};
    auto optSmall{CliOptions::Parse(std::span<const char* const>{argsSmall})};
    EXPECT_EQ(optSmall.width, 320u);
    EXPECT_EQ(optSmall.height, 240u);
}

TEST(CommandLineTest, ConflictingOptionsOrderPrecedence) {
    // --bounds then --no-bounds -> should be false
    const std::array<const char*, 3> argsFalse{"bgl_viewer", "--bounds", "--no-bounds"};
    auto optFalse{CliOptions::Parse(std::span<const char* const>{argsFalse})};
    EXPECT_FALSE(optFalse.enableBoundingBoxes);

    // --no-bounds then --bounds -> should be true
    const std::array<const char*, 3> argsTrue{"bgl_viewer", "--no-bounds", "--bounds"};
    auto optTrue{CliOptions::Parse(std::span<const char* const>{argsTrue})};
    EXPECT_TRUE(optTrue.enableBoundingBoxes);
}

TEST(CommandLineTest, PrintHelpAndVersionExecution) {
    EXPECT_NO_THROW(CliOptions::PrintHelp("bgl_viewer"));
    EXPECT_NO_THROW(CliOptions::PrintVersion());
    EXPECT_NO_THROW(CliOptions::PrintFormats());
}

TEST(CommandLineTest, WeatherEffectFlagsAndParameters) {
    // 1. Default weather options
    const std::array<const char*, 1> defaultArgs{"bgl_viewer"};
    auto optDefault{CliOptions::Parse(std::span<const char* const>{defaultArgs})};
    EXPECT_EQ(optDefault.weatherMode, 0u);
    EXPECT_FLOAT_EQ(optDefault.weatherIntensity, 1.0f);
    EXPECT_FLOAT_EQ(optDefault.windStrength, 0.3f);

    // 2. --rain flag with custom intensity and wind
    const std::array<const char*, 6> rainArgs{"bgl_viewer", "--rain", "--weather-intensity", "1.45", "--wind", "-0.6"};
    auto optRain{CliOptions::Parse(std::span<const char* const>{rainArgs})};
    EXPECT_EQ(optRain.weatherMode, 1u);
    EXPECT_NEAR(optRain.weatherIntensity, 1.45f, 1e-4f);
    EXPECT_NEAR(optRain.windStrength, -0.6f, 1e-4f);

    // 3. --snow flag
    const std::array<const char*, 2> snowArgs{"bgl_viewer", "--snow"};
    auto optSnow{CliOptions::Parse(std::span<const char* const>{snowArgs})};
    EXPECT_EQ(optSnow.weatherMode, 2u);

    // 4. --weather <clear|rain|snow>
    const std::array<const char*, 3> wRainArgs{"bgl_viewer", "--weather", "rain"};
    EXPECT_EQ(CliOptions::Parse(std::span<const char* const>{wRainArgs}).weatherMode, 1u);

    const std::array<const char*, 3> wSnowArgs{"bgl_viewer", "--weather", "snow"};
    EXPECT_EQ(CliOptions::Parse(std::span<const char* const>{wSnowArgs}).weatherMode, 2u);

    const std::array<const char*, 3> wClearArgs{"bgl_viewer", "--weather", "clear"};
    EXPECT_EQ(CliOptions::Parse(std::span<const char* const>{wClearArgs}).weatherMode, 0u);

    // 5. --fog and --smoke flags
    const std::array<const char*, 2> fogArgs{"bgl_viewer", "--fog"};
    EXPECT_EQ(CliOptions::Parse(std::span<const char* const>{fogArgs}).weatherMode, 3u);

    const std::array<const char*, 2> smokeArgs{"bgl_viewer", "--smoke"};
    EXPECT_EQ(CliOptions::Parse(std::span<const char* const>{smokeArgs}).weatherMode, 4u);

    const std::array<const char*, 3> wFogArgs{"bgl_viewer", "--weather", "fog"};
    EXPECT_EQ(CliOptions::Parse(std::span<const char* const>{wFogArgs}).weatherMode, 3u);

    const std::array<const char*, 3> wSmokeArgs{"bgl_viewer", "--weather", "smoke"};
    EXPECT_EQ(CliOptions::Parse(std::span<const char* const>{wSmokeArgs}).weatherMode, 4u);

    // 6. Day/Night cycle flags (--time, --day-night-cycle, --day-night-speed)
    const std::array<const char*, 6> dnArgs{"bgl_viewer",        "--time", "18.5", "--day-night-cycle",
                                            "--day-night-speed", "2.4"};
    const auto optDn{CliOptions::Parse(std::span<const char* const>{dnArgs})};
    EXPECT_NEAR(optDn.timeOfDay, 18.5f, 1e-4f);
    EXPECT_TRUE(optDn.enableDayNightCycle);
    EXPECT_NEAR(optDn.dayNightSpeed, 2.4f, 1e-4f);
}

TEST(CommandLineTest, WeatherAndDiurnalEdgeCasesAndPrecedence) {
    // 1. --weather none resets a prior --smoke flag back to 0 (Clear)
    const std::array<const char*, 4> resetArgs{"bgl_viewer", "--smoke", "--weather", "none"};
    const auto optReset{CliOptions::Parse(std::span<const char* const>{resetArgs})};
    EXPECT_EQ(optReset.weatherMode, 0u);

    // 2. Trailing flags without arguments do not crash or throw
    const std::array<const char*, 2> trailingTime{"bgl_viewer", "--time"};
    EXPECT_NO_THROW({
        const auto opt{CliOptions::Parse(std::span<const char* const>{trailingTime})};
        EXPECT_FLOAT_EQ(opt.timeOfDay, 14.0f);
    });

    const std::array<const char*, 2> trailingSpeed{"bgl_viewer", "--day-night-speed"};
    EXPECT_NO_THROW({
        const auto opt{CliOptions::Parse(std::span<const char* const>{trailingSpeed})};
        EXPECT_FLOAT_EQ(opt.dayNightSpeed, 1.0f);
    });
}

TEST(CommandLineTest, LodAndDebugViewCommandLineFlags) {
    // 1. Default LOD options
    const std::array<const char*, 1> defArgs{"bgl_viewer"};
    const auto optDef{CliOptions::Parse(std::span<const char* const>{defArgs})};
    EXPECT_TRUE(optDef.enableLod);
    EXPECT_FALSE(optDef.enableAutoLod);
    EXPECT_FLOAT_EQ(optDef.lodBias, 1.0f);
    EXPECT_EQ(optDef.debugViewMode, 0u);

    // 2. Custom LOD flags & heatmap
    const std::array<const char*, 6> lodArgs{"bgl_viewer", "--no-lod", "--auto-lod",
                                             "--lod-bias", "2.25",     "--lod-heatmap"};
    const auto optLod{CliOptions::Parse(std::span<const char* const>{lodArgs})};
    EXPECT_FALSE(optLod.enableLod);
    EXPECT_TRUE(optLod.enableAutoLod);
    EXPECT_NEAR(optLod.lodBias, 2.25f, 1e-4f);
    EXPECT_EQ(optLod.debugViewMode, 1u);

    // 3. Debug view modes
    const std::array<const char*, 3> normArgs{"bgl_viewer", "--debug-view", "normals"};
    EXPECT_EQ(CliOptions::Parse(std::span<const char* const>{normArgs}).debugViewMode, 2u);

    const std::array<const char*, 3> pbrArgs{"bgl_viewer", "--debug-view", "pbr"};
    EXPECT_EQ(CliOptions::Parse(std::span<const char* const>{pbrArgs}).debugViewMode, 3u);

    const std::array<const char*, 3> uvArgs{"bgl_viewer", "--debug-view", "uv"};
    EXPECT_EQ(CliOptions::Parse(std::span<const char* const>{uvArgs}).debugViewMode, 4u);

    const std::array<const char*, 3> litArgs{"bgl_viewer", "--debug-view", "lit"};
    EXPECT_EQ(CliOptions::Parse(std::span<const char* const>{litArgs}).debugViewMode, 0u);
}

TEST(CommandLineTest, InlineEqualsEndOfOptionsAndSymmetricToggles) {
    const std::array<const char*, 11> args{
        "bgl_viewer",      "--width=1920",   "--height=1080", "--asset=https://example.com/load?file=car.glb",
        "--weather=fog",   "--lod-bias=2.5", "--time=-2.0",   "--test-crash=fpe",
        "--shadows=false", "--quadtree",     "--no-quadtree",
    };
    const auto opt{CliOptions::Parse(std::span<const char* const>{args})};
    EXPECT_EQ(opt.width, 1920u);
    EXPECT_EQ(opt.height, 1080u);
    EXPECT_EQ(opt.assetPath, "https://example.com/load?file=car.glb");
    EXPECT_EQ(opt.weatherMode, 3u);
    EXPECT_NEAR(opt.lodBias, 2.5f, 1e-4f);
    EXPECT_NEAR(opt.timeOfDay, 22.0f, 1e-4f);
    EXPECT_TRUE(opt.testCrash);
    EXPECT_EQ(opt.testCrashSignal, 2);
    EXPECT_FALSE(opt.enableShadows);
    EXPECT_FALSE(opt.enableQuadtreeBounds);

    // Explicit --hud after --no-hud re-enables HUD (previously missing branch)
    const std::array<const char*, 5> toggleArgs{"bgl_viewer", "--no-hud", "--hud", "--day-night-cycle",
                                                "--no-day-night-cycle"};
    const auto toggled{CliOptions::Parse(std::span<const char* const>{toggleArgs})};
    EXPECT_TRUE(toggled.enableDebugOverlay);
    EXPECT_FALSE(toggled.enableDayNightCycle);

    // POSIX end-of-options marker allows asset paths starting with '-'
    const std::array<const char*, 3> dashArgs{"bgl_viewer", "--", "-dash-asset.glb"};
    const auto dashOpt{CliOptions::Parse(std::span<const char* const>{dashArgs})};
    EXPECT_EQ(dashOpt.assetPath, "-dash-asset.glb");
}

TEST(CommandLineTest, InfoActionDispatchAndApplicationConfigInheritance) {
    const std::array<const char*, 1> normalArgs{"bgl_viewer"};
    const auto normalOpt{CliOptions::Parse(std::span<const char* const>{normalArgs})};
    EXPECT_FALSE(normalOpt.DispatchInfoAction("bgl_viewer").has_value());

    const std::array<const char*, 2> helpArgs{"bgl_viewer", "-h"};
    EXPECT_EQ(CliOptions::Parse(std::span<const char* const>{helpArgs}).DispatchInfoAction("bgl_viewer"), 0);

    const std::array<const char*, 2> verArgs{"bgl_viewer", "--version"};
    EXPECT_EQ(CliOptions::Parse(std::span<const char* const>{verArgs}).DispatchInfoAction("bgl_viewer"), 0);

    const std::array<const char*, 2> fmtArgs{"bgl_viewer", "--formats"};
    EXPECT_EQ(CliOptions::Parse(std::span<const char* const>{fmtArgs}).DispatchInfoAction("bgl_viewer"), 0);

    // CliOptions directly slices into ApplicationConfig with zero field copy boilerplate
    const std::array<const char*, 5> cfgArgs{"bgl_viewer", "--width=1600", "--rain", "assets/Car.glb", "--headless"};
    const CliOptions cli = CliOptions::Parse(std::span<const char* const>{cfgArgs});
    const ApplicationConfig& cfg{cli};
    EXPECT_EQ(cfg.width, 1600u);
    EXPECT_EQ(cfg.weatherMode, 1u);
    EXPECT_EQ(cfg.assetPath, "assets/Car.glb");
    EXPECT_TRUE(cli.headless);
}

TEST(CommandLineTest, RejectsSwallowedFlagsInvalidEnumAndOutOfRangeValues) {
    // Missing value before a following flag must not swallow '--headless'
    const std::array<const char*, 3> swallowedArgs{"bgl_viewer", "-w", "--headless"};
    const auto swallowedOpt{CliOptions::Parse(std::span<const char* const>{swallowedArgs})};
    EXPECT_TRUE(swallowedOpt.headless);
    EXPECT_EQ(swallowedOpt.width, 1280u);

    // Invalid enum choice must not clobber previously set valid choice
    const std::array<const char*, 3> enumArgs{"bgl_viewer", "--weather=rain", "--weather=bogus"};
    const auto enumOpt{CliOptions::Parse(std::span<const char* const>{enumArgs})};
    EXPECT_EQ(enumOpt.weatherMode, 1u);

    // --no-shadows=false preserves/restores shadows, NaN float and huge integers are rejected
    const std::array<const char*, 4> edgeArgs{"bgl_viewer", "--no-shadows=false", "--lod-bias=nan",
                                              "--width=999999999"};
    const auto edgeOpt{CliOptions::Parse(std::span<const char* const>{edgeArgs})};
    EXPECT_TRUE(edgeOpt.enableShadows);
    EXPECT_FLOAT_EQ(edgeOpt.lodBias, 1.0f);
    EXPECT_EQ(edgeOpt.width, 1280u);
}

TEST(CommandLineTest, RejectsInvalidValuesAndFlagSwallowing) {
    // Missing value before another flag must NOT swallow '--headless' as the asset string
    const std::array<const char*, 3> swallowArgs{"bgl_viewer", "--asset", "--headless"};
    const auto swallowOpt{CliOptions::Parse(std::span<const char* const>{swallowArgs})};
    EXPECT_TRUE(swallowOpt.assetPath.empty());
    EXPECT_TRUE(swallowOpt.headless);

    // Unknown options are warned and ignored rather than becoming positional asset paths
    const std::array<const char*, 4> unknownArgs{"bgl_viewer", "--unknown-option", "--width=0", "--height=0"};
    const auto unknownOpt{CliOptions::Parse(std::span<const char* const>{unknownArgs})};
    EXPECT_TRUE(unknownOpt.assetPath.empty());
    EXPECT_EQ(unknownOpt.width, 1280u);
    EXPECT_EQ(unknownOpt.height, 720u);
}

TEST(CommandLineTest, BackendAndValidationFlags) {
    const std::array<const char*, 4> vkArgs{"bgl_viewer", "-b", "vulkan", "--validation"};
    const auto vkOpt{CliOptions::Parse(std::span<const char* const>{vkArgs})};
    EXPECT_EQ(vkOpt.backend, bgl::core::BackendType::Vulkan);
    EXPECT_TRUE(vkOpt.enableValidation);

    const std::array<const char*, 2> wgpuArgs{"bgl_viewer", "--backend=webgpu"};
    const auto wgpuOpt{CliOptions::Parse(std::span<const char* const>{wgpuArgs})};
    EXPECT_EQ(wgpuOpt.backend, bgl::core::BackendType::WebGpu);
    EXPECT_FALSE(wgpuOpt.enableValidation);

    const std::array<const char*, 4> invalidBackendArgs{"bgl_viewer", "--backend=vulkan", "--backend=invalid_api",
                                                        "--no-validation"};
    const auto invOpt{CliOptions::Parse(std::span<const char* const>{invalidBackendArgs})};
    EXPECT_EQ(invOpt.backend, bgl::core::BackendType::Vulkan);
    EXPECT_FALSE(invOpt.enableValidation);
}
