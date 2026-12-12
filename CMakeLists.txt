cmake_minimum_required(VERSION 3.28)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" BGL_PROJECT_VERSION LIMIT_COUNT 1)
string(STRIP "${BGL_PROJECT_VERSION}" BGL_PROJECT_VERSION)
project(bgl_engine VERSION ${BGL_PROJECT_VERSION} LANGUAGES C CXX)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)
include(CheckPIESupported)
check_pie_supported()

# ==============================================================================
# RPATH Configuration for Native Desktop Execution
# ==============================================================================
set(CMAKE_SKIP_BUILD_RPATH FALSE)
set(CMAKE_BUILD_WITH_INSTALL_RPATH FALSE)
set(CMAKE_BUILD_RPATH
    "${CMAKE_CURRENT_BINARY_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/wgpu-native/lib"
)
set(CMAKE_BUILD_RPATH_USE_ORIGIN TRUE)
set(CMAKE_INSTALL_RPATH
    "$ORIGIN"
    "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}"
)
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH FALSE)

# ==============================================================================
# Subsystem and Feature Options
# ==============================================================================
option(BGL_ENABLE_AUDIO        "Enable 3D Spatial Audio via miniaudio"          ON)
option(BGL_ENABLE_GAMEPAD      "Enable Gamepad controller support"              ON)
option(BGL_ENABLE_SKYBOX       "Enable Skybox and reflections"                  ON)
option(BGL_ENABLE_CURL         "Enable HTTP/HTTPS URL fetching (libcurl)"       ON)
option(BGL_ENABLE_MODEL_TOYCAR "Include default ToyCar.glb model"               ON)
option(BGL_BUILD_TESTING       "Build GTest unit test suite"                    ON)
option(BGL_BUILD_FUZZING       "Build libFuzzer fuzzing targets"                OFF)

# Texture Decoder Options
option(BGL_ENABLE_PNG          "Enable PNG texture format decoding (libpng)"         ON)
option(BGL_ENABLE_JPEG         "Enable JPEG texture format decoding (libjpeg-turbo)" ON)
option(BGL_ENABLE_WEBP         "Enable WebP texture format decoding (libwebp)"       ON)
option(BGL_ENABLE_KTX          "Enable KTX/KTX2 texture format decoding (libktx)"    ON)

# ==============================================================================
# Centralized Version Configuration (generated in binary dir)
# ==============================================================================
configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core/Version.hpp.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/include/core/Version.hpp
    @ONLY
)

# ==============================================================================
# Common Interface Target: bgl_common_settings
# Encapsulates C++23 standard, warning flags, optimizations, and include paths
# ==============================================================================
add_library(bgl_common_settings INTERFACE)

target_compile_features(bgl_common_settings INTERFACE cxx_std_23)
target_compile_definitions(bgl_common_settings INTERFACE GLM_ENABLE_EXPERIMENTAL)
set_target_properties(bgl_common_settings PROPERTIES
    INTERFACE_POSITION_INDEPENDENT_CODE ON
)

target_include_directories(bgl_common_settings INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/generated/include>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
)

# Compiler Warning, Hardening, and Optimization Flags
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(bgl_common_settings INTERFACE
        -Wall
        -Wextra
        -Wpedantic
        -Wno-unused-parameter
        -Wformat
        -Wformat-security
        -Werror=format-security
        $<$<CONFIG:Release>:-O3>
        $<$<CONFIG:Release>:-fno-math-errno>
    )
    if(NOT EMSCRIPTEN)
        target_compile_options(bgl_common_settings INTERFACE
            -fstack-protector-strong
            -fstack-clash-protection
            -fno-delete-null-pointer-checks
            $<$<CONFIG:Release>:-U_FORTIFY_SOURCE>
            $<$<CONFIG:Release>:-D_FORTIFY_SOURCE=3>
            $<$<CONFIG:Release>:-D_GLIBCXX_ASSERTIONS>
        )
        if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$")
            target_compile_options(bgl_common_settings INTERFACE -fcf-protection=full)
        endif()
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            target_link_options(bgl_common_settings INTERFACE
                -Wl,-z,relro,-z,now
                -Wl,-z,noexecstack
            )
        endif()
    endif()
endif()

# Propagate Feature Flags
if(BGL_ENABLE_AUDIO AND NOT EMSCRIPTEN)
    target_compile_definitions(bgl_common_settings INTERFACE BGL_ENABLE_AUDIO)
endif()
if(BGL_ENABLE_GAMEPAD)
    target_compile_definitions(bgl_common_settings INTERFACE BGL_ENABLE_GAMEPAD)
endif()
if(BGL_ENABLE_SKYBOX)
    target_compile_definitions(bgl_common_settings INTERFACE BGL_ENABLE_SKYBOX)
endif()
if(BGL_ENABLE_MODEL_TOYCAR)
    target_compile_definitions(bgl_common_settings INTERFACE BGL_ENABLE_MODEL_TOYCAR)
endif()

if(EMSCRIPTEN)
    target_compile_definitions(bgl_common_settings INTERFACE BGL_PLATFORM_WASM)
    set(BGL_LIB_TYPE STATIC)
else()
    target_compile_definitions(bgl_common_settings INTERFACE BGL_PLATFORM_NATIVE)
    set(BGL_LIB_TYPE SHARED)
endif()

# ==============================================================================
# Find External Dependencies (Conan 2.x & System Packages)
# ==============================================================================
list(PREPEND CMAKE_PREFIX_PATH
    "${CMAKE_BINARY_DIR}"
    "${CMAKE_BINARY_DIR}/generators"
    "${CMAKE_BINARY_DIR}/Release/generators"
    "${CMAKE_BINARY_DIR}/Debug/generators"
)

find_package(fastgltf REQUIRED CONFIG)
find_package(glm REQUIRED CONFIG)
find_package(spdlog REQUIRED CONFIG)
if(BGL_ENABLE_AUDIO AND NOT EMSCRIPTEN)
    find_package(miniaudio REQUIRED CONFIG)
endif()
find_package(freetype REQUIRED CONFIG)
find_package(harfbuzz REQUIRED CONFIG)

if(BGL_ENABLE_PNG)
    find_package(PNG REQUIRED CONFIG)
endif()
if(BGL_ENABLE_JPEG)
    find_package(libjpeg-turbo REQUIRED CONFIG)
endif()
if(BGL_ENABLE_WEBP)
    find_package(WebP REQUIRED CONFIG)
endif()
if(BGL_ENABLE_KTX)
    find_package(Ktx REQUIRED CONFIG)
endif()
if(NOT EMSCRIPTEN)
    find_package(VulkanHeaders REQUIRED CONFIG)
    find_package(VulkanMemoryAllocator REQUIRED CONFIG)
endif()

# Canonical Conan Target Selection
if(TARGET spdlog::spdlog_header_only)
    set(BGL_SPDLOG_TARGET spdlog::spdlog_header_only)
else()
    set(BGL_SPDLOG_TARGET spdlog::spdlog)
endif()

if(TARGET glm::glm-header-only)
    set(BGL_GLM_TARGET glm::glm-header-only)
else()
    set(BGL_GLM_TARGET glm::glm)
endif()

# Platform Native Windowing & Hardware Dependencies
if(NOT EMSCRIPTEN)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)

    if(BGL_ENABLE_CURL)
        pkg_check_modules(CURL REQUIRED IMPORTED_TARGET libcurl)
    endif()

    # Verify and import prebuilt wgpu-native shared library
    set(_WGPU_LIB "${CMAKE_CURRENT_SOURCE_DIR}/third_party/wgpu-native/lib/libwgpu_native.so")
    set(_WGPU_SUM_FILE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/wgpu-native/wgpu-native-meta/SHA256SUMS")
    if(NOT EXISTS "${_WGPU_SUM_FILE}" OR NOT EXISTS "${_WGPU_LIB}")
        message(FATAL_ERROR "Missing prebuilt wgpu-native library ('${_WGPU_LIB}') or SHA256SUMS manifest ('${_WGPU_SUM_FILE}').")
    endif()
    file(STRINGS "${_WGPU_SUM_FILE}" _WGPU_SUM_LINES LIMIT_COUNT 1)
    string(REGEX MATCH "^[0-9a-fA-F]+" _WGPU_EXPECTED_SHA256 "${_WGPU_SUM_LINES}")
    file(SHA256 "${_WGPU_LIB}" _WGPU_ACTUAL_SHA256)
    string(TOLOWER "${_WGPU_EXPECTED_SHA256}" _WGPU_EXPECTED_SHA256)
    string(TOLOWER "${_WGPU_ACTUAL_SHA256}" _WGPU_ACTUAL_SHA256)
    if(NOT "${_WGPU_EXPECTED_SHA256}" STREQUAL "${_WGPU_ACTUAL_SHA256}")
        message(FATAL_ERROR "SHA256 mismatch for libwgpu_native.so: expected ${_WGPU_EXPECTED_SHA256}, got ${_WGPU_ACTUAL_SHA256}")
    endif()
    message(STATUS "Verified libwgpu_native.so SHA256 (${_WGPU_ACTUAL_SHA256})")

    # Interface Target for wgpu-native using -l:libwgpu_native.so so DT_NEEDED records only
    # the filename (prebuilt libwgpu_native.so lacks DT_SONAME, which otherwise embeds host paths).
    add_library(wgpu_native INTERFACE)
    target_include_directories(wgpu_native SYSTEM INTERFACE
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/wgpu-native/include"
    )
    target_link_directories(wgpu_native INTERFACE
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/wgpu-native/lib"
    )
    target_link_libraries(wgpu_native INTERFACE "$<LINK_ONLY:-l:libwgpu_native.so>")
endif()

# Diagnostic Status Report
message(STATUS "--------------------------------------------------------------------------------")
message(STATUS "bgl-Engine Configuration (${PROJECT_VERSION}):")
message(STATUS "  - Target Platform:     ${CMAKE_SYSTEM_NAME} (${CMAKE_SYSTEM_PROCESSOR})")
message(STATUS "  - Compiler:            ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "  - Build Type:          ${CMAKE_BUILD_TYPE}")
message(STATUS "  - Library Type:        ${BGL_LIB_TYPE}")
message(STATUS "  - 3D Audio:            ${BGL_ENABLE_AUDIO}")
message(STATUS "  - Gamepad Support:     ${BGL_ENABLE_GAMEPAD}")
message(STATUS "  - Atmospheric Skybox:  ${BGL_ENABLE_SKYBOX}")
message(STATUS "  - libcurl Fetching:    ${BGL_ENABLE_CURL}")
message(STATUS "  - Texture Decoders:    PNG=${BGL_ENABLE_PNG} JPEG=${BGL_ENABLE_JPEG} WebP=${BGL_ENABLE_WEBP} KTX2=${BGL_ENABLE_KTX}")
message(STATUS "  - Unit Test Suite:     ${BGL_BUILD_TESTING}")
message(STATUS "--------------------------------------------------------------------------------")

# ==============================================================================
# 1. libbgl_core
# ==============================================================================
add_library(bgl_core ${BGL_LIB_TYPE}
    src/core/Log.cpp
    src/core/MemoryPool.cpp
    src/core/ThreadPool.cpp
    src/core/NetworkFetcher.cpp
    src/core/NetworkUri.cpp
    src/core/Gamepad.cpp
    src/core/Camera.cpp
    src/core/CrashHandler.cpp
    src/core/MemoryTracker.cpp
    src/core/Sprite.cpp
)
target_include_directories(bgl_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/third_party>
)
target_link_libraries(bgl_core PUBLIC
    bgl_common_settings
    ${BGL_SPDLOG_TARGET}
    ${BGL_GLM_TARGET}
)

if(NOT EMSCRIPTEN)
    target_link_libraries(bgl_core PUBLIC PkgConfig::SDL2 ${CMAKE_DL_LIBS})

    if(BGL_ENABLE_CURL AND TARGET PkgConfig::CURL)
        target_link_libraries(bgl_core PUBLIC PkgConfig::CURL)
        target_compile_definitions(bgl_core PUBLIC BGL_HAS_CURL)
    endif()

    # C++23 std::stacktrace feature detection
    include(CheckCXXSourceCompiles)
    set(_PREV_REQ_FLAGS "${CMAKE_REQUIRED_FLAGS}")
    set(CMAKE_REQUIRED_FLAGS "-std=c++23")
    check_cxx_source_compiles("
    #include <stacktrace>
    int main() { (void)std::stacktrace::current(); }
    " BGL_HAVE_STD_STACKTRACE_BUILTIN)

    if(BGL_HAVE_STD_STACKTRACE_BUILTIN)
        target_compile_definitions(bgl_core PUBLIC BGL_HAS_STD_STACKTRACE)
    else()
        set(CMAKE_REQUIRED_LIBRARIES stdc++exp)
        check_cxx_source_compiles("
        #include <stacktrace>
        int main() { (void)std::stacktrace::current(); }
        " BGL_HAVE_STD_STACKTRACE_EXP)
        unset(CMAKE_REQUIRED_LIBRARIES)
        if(BGL_HAVE_STD_STACKTRACE_EXP)
            target_link_libraries(bgl_core PUBLIC stdc++exp)
            target_compile_definitions(bgl_core PUBLIC BGL_HAS_STD_STACKTRACE)
        endif()
    endif()
    set(CMAKE_REQUIRED_FLAGS "${_PREV_REQ_FLAGS}")
    unset(_PREV_REQ_FLAGS)
endif()

# ==============================================================================
# 1b. libbgl_rhi (Backend-Agnostic C++23 Render Hardware Interface)
# ==============================================================================
add_library(bgl_rhi ${BGL_LIB_TYPE}
    src/rhi/Device.cpp
    src/rhi/webgpu/WebGpuTypes.cpp
    src/rhi/webgpu/WebGpuBackend.cpp
    src/rhi/webgpu/WebGpuResources.cpp
    src/rhi/webgpu/WebGpuPipelines.cpp
    src/rhi/webgpu/WebGpuCommand.cpp
    src/rhi/vulkan/VulkanTypes.cpp
    src/rhi/vulkan/VulkanBackend.cpp
    src/rhi/vulkan/VulkanSwapchain.cpp
    src/rhi/vulkan/VulkanResources.cpp
    src/rhi/vulkan/VulkanPipelines.cpp
    src/rhi/vulkan/VulkanCommand.cpp
)
target_link_libraries(bgl_rhi PUBLIC bgl_core)
if(NOT EMSCRIPTEN)
    target_link_libraries(bgl_rhi PRIVATE
        wgpu_native
        vulkan-headers::vulkan-headers
        GPUOpen::VulkanMemoryAllocator
    )
else()
    target_compile_options(bgl_rhi PUBLIC "--use-port=emdawnwebgpu")
    target_link_options(bgl_rhi PUBLIC "--use-port=emdawnwebgpu")
endif()
add_library(bgl::rhi ALIAS bgl_rhi)

# ==============================================================================
# 2. libbgl_audio
# ==============================================================================
add_library(bgl_audio ${BGL_LIB_TYPE}
    src/audio/SoundEngine.cpp
)
target_link_libraries(bgl_audio PUBLIC bgl_core)
if(BGL_ENABLE_AUDIO AND NOT EMSCRIPTEN)
    target_link_libraries(bgl_audio PUBLIC miniaudio::miniaudio)
endif()
add_library(bgl::audio ALIAS bgl_audio)

# ==============================================================================
# 3. libbgl_scene
# ==============================================================================
add_library(bgl_scene ${BGL_LIB_TYPE}
    src/scene/Scene.cpp
    src/scene/SceneMeshOps.cpp
    src/scene/Animation.cpp
    src/scene/TextureDecoder.cpp
    src/scene/TextureDecoderHdr.cpp
    src/scene/AssetManager.cpp
    src/scene/FastGltfLoader.cpp
    src/scene/FastGltfParser.cpp
    src/scene/FastGltfSceneBuilder.cpp
    src/scene/Quadtree.cpp
    src/scene/RayPicker.cpp
)
target_link_libraries(bgl_scene PUBLIC
    bgl_core
    bgl_rhi
    bgl_audio
    fastgltf::fastgltf
)

if(BGL_ENABLE_PNG)
    target_compile_definitions(bgl_scene PUBLIC BGL_ENABLE_PNG)
    target_link_libraries(bgl_scene PUBLIC PNG::PNG)
endif()
if(BGL_ENABLE_JPEG)
    target_compile_definitions(bgl_scene PUBLIC BGL_ENABLE_JPEG)
    target_link_libraries(bgl_scene PUBLIC libjpeg-turbo::libjpeg-turbo)
endif()
if(BGL_ENABLE_WEBP)
    target_compile_definitions(bgl_scene PUBLIC BGL_ENABLE_WEBP)
    if(TARGET libwebp::libwebp)
        target_link_libraries(bgl_scene PUBLIC libwebp::libwebp)
    elseif(TARGET WebP::webp)
        target_link_libraries(bgl_scene PUBLIC WebP::webp)
    endif()
endif()
if(BGL_ENABLE_KTX)
    target_compile_definitions(bgl_scene PUBLIC BGL_ENABLE_KTX)
    target_link_libraries(bgl_scene PUBLIC KTX::ktx)
endif()
add_library(bgl::scene ALIAS bgl_scene)

# ==============================================================================
# 4. libbgl_gpu
# ==============================================================================
add_library(bgl_gpu ${BGL_LIB_TYPE}
    src/gpu/Context.cpp
    src/gpu/ShaderManager.cpp
    src/gpu/Skybox.cpp
    src/gpu/SpriteRenderer.cpp
    src/gpu/AabbRenderer.cpp
    src/gpu/ShadowPass.cpp
    src/gpu/PostProcessPass.cpp
    src/gpu/PostProcessPassRender.cpp
    src/gpu/PostProcessPassTargets.cpp
    src/gpu/GpuCuller.cpp
    src/gpu/GpuRayPicker.cpp
    src/gpu/RayTracingScene.cpp
    src/gpu/RayTracingSceneBvh.cpp
    src/gpu/RayTracingPass.cpp
    src/gpu/RayTracingPassPipelines.cpp
    src/gpu/RayTracingPassTargets.cpp
    src/gpu/Pipeline.cpp
    src/gpu/PipelineEffects.cpp
    src/gpu/PipelineIBL.cpp
    src/gpu/PipelineMath.cpp
    src/gpu/PipelineRender.cpp
    src/gpu/PipelineScene.cpp
)
target_link_libraries(bgl_gpu PUBLIC bgl_core bgl_rhi bgl_scene)
add_library(bgl::core ALIAS bgl_core)
add_library(bgl::gpu ALIAS bgl_gpu)

# ==============================================================================
# 5. libbgl_ui (Retained UI, Font Engine, FreeType 2, HarfBuzz & Overlays)
# ==============================================================================
add_library(bgl_ui ${BGL_LIB_TYPE}
    src/ui/UiBuilder.cpp
    src/ui/UiBuilderWidgets.cpp
    src/ui/UiGpu.cpp
    src/ui/UiInput.cpp
    src/ui/UiInputKeyboard.cpp
    src/ui/UiInputPointer.cpp
    src/ui/UiLayout.cpp
    src/ui/UiOverlays.cpp
    src/ui/UiTree.cpp
    src/ui/UiWidgetBuilders.cpp
    src/ui/UiWidgetProps.cpp
    src/ui/UiWidgetValues.cpp
    src/ui/font/UiEmbeddedFont.cpp
    src/ui/font/UiFontAtlas.cpp
    src/ui/font/UiFontLibrary.cpp
    src/ui/font/UiTextShaper.cpp
)
target_link_libraries(bgl_ui PUBLIC
    bgl_core
    bgl_rhi
    Freetype::Freetype
    harfbuzz::harfbuzz
)
if(UNIX AND NOT APPLE AND NOT EMSCRIPTEN AND NOT ANDROID)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(FONTCONFIG QUIET IMPORTED_TARGET fontconfig)
        if(TARGET PkgConfig::FONTCONFIG)
            target_link_libraries(bgl_ui PRIVATE PkgConfig::FONTCONFIG)
            target_compile_definitions(bgl_ui PRIVATE BGL_HAS_FONTCONFIG=1)
        endif()
    endif()
endif()
add_library(bgl::ui ALIAS bgl_ui)

# ==============================================================================
# 6b. libbgl_engine (reusable runtime core)
# ==============================================================================
add_library(bgl_engine ${BGL_LIB_TYPE}
    src/engine/App.cpp
    src/engine/Engine.cpp
    src/engine/EngineCore.cpp
    src/engine/EngineCoreScene.cpp
    src/engine/EngineImpl.cpp
    src/engine/Entity.cpp
    src/engine/EntityOps.cpp
    src/engine/Gui.cpp
    src/engine/GuiWidgets.cpp
    src/engine/Input.cpp
    src/engine/InputBackendSdl.cpp
)
target_include_directories(bgl_engine PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
target_link_libraries(bgl_engine PUBLIC
    bgl_gpu
    bgl_scene
    bgl_ui
)
add_library(bgl::engine ALIAS bgl_engine)

# ==============================================================================
# 7. libbgl_viewer_lib, Viewer Executable & Native Test Targets
# ==============================================================================
if(NOT EMSCRIPTEN)
    add_library(bgl_viewer_lib ${BGL_LIB_TYPE}
        apps/viewer/Application.cpp
        apps/viewer/ApplicationInput.cpp
        apps/viewer/ApplicationModelLoader.cpp
        apps/viewer/ApplicationUI.cpp
        apps/viewer/ApplicationUITabs.cpp
        apps/viewer/CommandLine.cpp
    )
    target_include_directories(bgl_viewer_lib PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/apps>
    )
    target_link_libraries(bgl_viewer_lib PUBLIC
        bgl_engine
        bgl_scene
        bgl_ui
    )

    add_executable(bgl_viewer
        apps/viewer/main.cpp
    )
    target_link_libraries(bgl_viewer PRIVATE bgl_viewer_lib)
endif()

# ==============================================================================
# 9. Unit Testing Suite (GTest)
# ==============================================================================
if(BGL_BUILD_TESTING AND NOT EMSCRIPTEN)
    enable_testing()
    find_package(GTest REQUIRED CONFIG)
    add_executable(bgl_unit_tests
        tests/test_main.cpp
        tests/test_memory_pool.cpp
        tests/test_asset_manager.cpp
        tests/test_types_math.cpp
        tests/test_camera.cpp
        tests/test_quadtree_lod.cpp
        tests/test_ray_picker.cpp
        tests/test_gltf_loader.cpp
        tests/test_texture_decoders.cpp
        tests/test_text_rendering.cpp
        tests/test_retained_ui.cpp
        tests/test_crash_handler.cpp
        tests/test_command_line.cpp
        tests/test_rendering_features.cpp
        tests/test_pbr_weather_lod.cpp
        tests/test_shaders_pipeline_safety.cpp
        tests/test_golden_image.cpp
        tests/test_wgsl_compilation.cpp
        tests/test_animation.cpp
        tests/test_thread_pool.cpp
        tests/test_audio_engine.cpp
        tests/test_render_settings.cpp
        tests/test_input_state.cpp
        tests/test_entity.cpp
        tests/test_engine_api.cpp
        tests/test_sprites.cpp
        tests/test_ray_tracing.cpp
        tests/test_network_fetcher.cpp
        tests/test_rhi.cpp
        tests/test_scene_mesh.cpp
    )

    if(TARGET GTest::gtest)
        target_link_libraries(bgl_unit_tests PRIVATE bgl_viewer_lib GTest::gtest GTest::gtest_main)
    else()
        target_link_libraries(bgl_unit_tests PRIVATE bgl_viewer_lib gtest::gtest gtest::gtest_main)
    endif()
    target_compile_definitions(bgl_unit_tests PRIVATE BGL_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

    add_test(NAME AllUnitTests COMMAND bgl_unit_tests)
    set_tests_properties(AllUnitTests PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        ENVIRONMENT "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/lsan.supp"
    )

    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_FOUND)
        add_test(NAME LayeringCheck COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_layering.py")
        add_test(NAME ShaderSyncCheck COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_shader_sync.py")
    endif()

    add_test(NAME NativeHeadlessSmokeTest COMMAND bgl_viewer --headless assets/ToyCar.glb)
    set_tests_properties(NativeHeadlessSmokeTest PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        TIMEOUT 30
        ENVIRONMENT "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/lsan.supp"
    )

    find_program(NODE_EXECUTABLE node)
    if(NODE_EXECUTABLE)
        add_test(NAME WebGPUPipelineTest COMMAND ${NODE_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_webgpu_path.js")
        set_tests_properties(WebGPUPipelineTest PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        )

        add_test(NAME WebUnitTests COMMAND ${NODE_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_web_unit.js")
        set_tests_properties(WebUnitTests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        )
    endif()

    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_FOUND)
        add_test(NAME BrowserE2ETest COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_browsers_e2e.py")
        set_tests_properties(BrowserE2ETest PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        )
    endif()
endif()

option(BGL_BUILD_SAMPLES "Build engine samples" ON)
if(BGL_BUILD_SAMPLES AND NOT EMSCRIPTEN)
    add_subdirectory(samples)
endif()

# ==============================================================================
# 10. Fuzzing Targets (libFuzzer)
# ==============================================================================
if(BGL_BUILD_FUZZING)
    if(EMSCRIPTEN OR NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "BGL_BUILD_FUZZING=ON requires native Clang (libFuzzer).")
    endif()
    target_compile_options(bgl_common_settings INTERFACE -fsanitize=fuzzer-no-link,address)
    target_link_options(bgl_common_settings INTERFACE -fsanitize=address)

    add_executable(fuzz_texture_decoder tests/fuzz/fuzz_texture_decoder.cpp)
    target_link_libraries(fuzz_texture_decoder PRIVATE bgl_scene)
    target_compile_options(fuzz_texture_decoder PRIVATE -fsanitize=fuzzer,address)
    target_link_options(fuzz_texture_decoder PRIVATE -fsanitize=fuzzer,address)

    add_executable(fuzz_gltf_loader tests/fuzz/fuzz_gltf_loader.cpp)
    target_link_libraries(fuzz_gltf_loader PRIVATE bgl_scene)
    target_compile_options(fuzz_gltf_loader PRIVATE -fsanitize=fuzzer,address)
    target_link_options(fuzz_gltf_loader PRIVATE -fsanitize=fuzzer,address)
endif()

# ==============================================================================
# 11. Packaging & Web Distribution Targets
# ==============================================================================
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    add_custom_target(package_web
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/scripts/package_web.py
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        COMMENT "Packaging minimal self-contained web app into dist/bgl_web_app_minimal.zip"
        VERBATIM
    )
endif()

find_package(Doxygen QUIET OPTIONAL_COMPONENTS dot)
if(DOXYGEN_FOUND)
    add_custom_target(docs
        COMMAND ${DOXYGEN_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/Doxyfile
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        COMMENT "Generating online-ready Doxygen HTML documentation in build/docs/html/"
        VERBATIM
    )
endif()

# ==============================================================================
# 12. Standard Installation Rules (GNUInstallDirs)
# ==============================================================================
include(GNUInstallDirs)

set(_BGL_INSTALL_TARGETS
    bgl_engine
    bgl_ui
    bgl_scene
    bgl_audio
    bgl_gpu
    bgl_rhi
    bgl_core
)
if(TARGET bgl_viewer_lib)
    list(PREPEND _BGL_INSTALL_TARGETS bgl_viewer_lib)
endif()
if(TARGET bgl_viewer)
    list(PREPEND _BGL_INSTALL_TARGETS bgl_viewer)
endif()

install(TARGETS ${_BGL_INSTALL_TARGETS}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/bgl"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/Camera.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/Log.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/Sprite.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/Types.hpp"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/core"
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/wgpu-native/lib/libwgpu_native.so")
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/third_party/wgpu-native/lib/libwgpu_native.so"
        DESTINATION ${CMAKE_INSTALL_LIBDIR}
    )
endif()

if(IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/assets")
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/assets"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/bgl_engine
    )
endif()

