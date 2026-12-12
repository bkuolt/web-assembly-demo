from pathlib import Path
from conan import ConanFile
from conan.tools.cmake import cmake_layout, CMakeToolchain, CMakeDeps


def _read_project_version() -> str:
    return Path(__file__).resolve().with_name("VERSION").read_text(encoding="utf-8").strip()


class BglEngineRecipe(ConanFile):
    name = "bgl_engine"
    version = _read_project_version()
    package_type = "application"
    required_conan_version = ">=2.28"
    settings = "os", "arch", "compiler", "build_type"

    options = {
        "with_audio": [True, False],
        "with_testing": [True, False],
        "with_png": [True, False],
        "with_jpeg": [True, False],
        "with_webp": [True, False],
        "with_ktx": [True, False]
    }
    default_options = {
        "with_audio": True,
        "with_testing": True,
        "with_png": True,
        "with_jpeg": True,
        "with_webp": True,
        "with_ktx": True,
        "spdlog/*:header_only": True,
        "harfbuzz/*:with_glib": False
    }

    def requirements(self):
        self.requires("fastgltf/0.7.2")
        self.requires("glm/1.0.3")
        self.requires("spdlog/1.15.3")
        if self.options.with_png:
            self.requires("libpng/1.6.59")
        if self.options.with_jpeg:
            self.requires("libjpeg-turbo/3.2.0")
        if self.options.with_webp:
            self.requires("libwebp/1.6.0")
        if self.options.with_ktx:
            self.requires("ktx/4.4.2")
        if self.options.with_audio:
            self.requires("miniaudio/0.11.25")
        self.requires("freetype/2.13.2")
        self.requires("harfbuzz/11.4.1")
        if self.settings.os != "Emscripten":
            self.requires("vulkan-headers/1.4.357.0")
            self.requires("vulkan-memory-allocator/3.3.0")
        if self.options.with_testing:
            self.requires("gtest/1.17.0")

    def layout(self):
        cmake_layout(self)

    def generate(self):
        deps = CMakeDeps(self)
        deps.generate()
        tc = CMakeToolchain(self)
        tc.variables["CMAKE_CXX_STANDARD"] = "23"
        tc.variables["CMAKE_CXX_STANDARD_REQUIRED"] = "ON"
        tc.variables["CMAKE_CXX_EXTENSIONS"] = "OFF"
        tc.variables["BGL_ENABLE_AUDIO"] = "ON" if self.options.with_audio else "OFF"
        tc.variables["BGL_BUILD_TESTING"] = "ON" if self.options.with_testing else "OFF"
        tc.variables["BGL_ENABLE_PNG"] = "ON" if self.options.with_png else "OFF"
        tc.variables["BGL_ENABLE_JPEG"] = "ON" if self.options.with_jpeg else "OFF"
        tc.variables["BGL_ENABLE_WEBP"] = "ON" if self.options.with_webp else "OFF"
        tc.variables["BGL_ENABLE_KTX"] = "ON" if self.options.with_ktx else "OFF"
        tc.user_presets_path = "ConanPresets.json"
        tc.generate()

