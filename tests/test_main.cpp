/**
 * @file test_main.cpp
 * @brief GTest main entrypoint.
 */
#include "core/Log.hpp"
#include <filesystem>
#include <gtest/gtest.h>

int main(int argc, char** argv) {
#ifdef BGL_SOURCE_DIR
    std::error_code ec;
    if (!std::filesystem::exists("assets/ToyCar.glb", ec)) {
        std::filesystem::current_path(BGL_SOURCE_DIR, ec);
    }
#endif
    ::testing::InitGoogleTest(&argc, argv);
    bgl::core::InitLogging("warn");
    return RUN_ALL_TESTS();
}
