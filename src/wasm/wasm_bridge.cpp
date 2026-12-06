/**
 * @file wasm_bridge.cpp
 * @brief Standalone C++23 WebAssembly engine bridge compiled via Emscripten to web/dist/bgl_engine.wasm.
 *
 * Designed for direct instantiation with `WebAssembly.Memory({ initial: 256, maximum: 1024 })`
 * under `{ env: { memory } }` with zero WASI or host-JS stub imports.
 */

#include "wasm/WasmAllocator.hpp"
#include "wasm/WasmGltfScanner.hpp"
#include <array>
#include <cstddef>
#include <cstdint>

namespace {

using bgl::wasm_detail::ByteSpan;
using bgl::wasm_detail::CountArrayElementsForKey;
using bgl::wasm_detail::ExtractGltfJsonSlice;
using bgl::wasm_detail::ExtractSceneVec3Bounds;
using bgl::wasm_detail::WasmFree;
using bgl::wasm_detail::WasmMalloc;

inline bool IsFiniteF(float x) noexcept {
    return (x - x) == 0.0f;
}

inline float AbsF(float x) noexcept {
    return x < 0.0f ? -x : x;
}

inline float ClampF(float v, float lo, float hi) noexcept {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline float FastSin(float x) noexcept {
    // Reject NaN/Inf in freestanding wasm (zero libm dependency) so range reduction never spins.
    if (!IsFiniteF(x)) {
        return 0.0f;
    }
    constexpr float kPi = 3.14159265358979323846f;
    constexpr float kHalfPi = 1.57079632679489661923f;
    constexpr float kTwoPi = 6.28318530717958647692f;
    constexpr float kInvTwoPi = 1.0f / kTwoPi;
    const float turns = x * kInvTwoPi;
    if (AbsF(turns) < 1e7f) {
        const float rounded = static_cast<float>(static_cast<int32_t>(turns + (turns >= 0.0f ? 0.5f : -0.5f)));
        x -= rounded * kTwoPi;
    } else {
        x = 0.0f;
    }
    if (x > kHalfPi) {
        x = kPi - x;
    } else if (x < -kHalfPi) {
        x = -kPi - x;
    }
    const float x2 = x * x;
    return x * (1.0f - x2 * (1.0f / 6.0f - x2 * (1.0f / 120.0f - x2 * (1.0f / 5040.0f))));
}

inline float FastCos(float x) noexcept {
    return FastSin(x + 1.57079632679489661923f);
}

inline float FastSqrt(float x) noexcept {
    if (!IsFiniteF(x) || x <= 0.0f) {
        return 0.0f;
    }
    float guess = x > 1.0f ? x * 0.5f : 1.0f;
    for (int i = 0; i < 8; ++i) {
        guess = 0.5f * (guess + x / guess);
    }
    return guess;
}

inline float FastTanHalfFov45() noexcept {
    // tan(22.5 deg) = sqrt(2) - 1
    return 0.4142135623730950488f;
}

struct CameraBookmark {
    float yaw{0.0f};
    float pitch{0.25f};
    float distance{5.0f};
    float targetX{0.0f};
    float targetY{0.0f};
    float targetZ{0.0f};
    bool valid{false};
};

struct EngineState {
    int width{1280};
    int height{720};
    bool initialized{false};

    // Scene metadata
    int nodeCount{0};
    int cameraCount{0};
    int meshCount{0};
    int animationCount{0};
    int selectedNode{-1};
    int activeCamera{-1};
    int activeAnimation{-1};
    bool animationPlaying{true};
    bool hasBounds{false};
    float sceneMin[3]{-0.5f, -0.5f, -0.5f};
    float sceneMax[3]{0.5f, 0.5f, 0.5f};
    float sceneCenter[3]{0.0f, 0.0f, 0.0f};
    float sceneRadius{1.0f};

    // Feature toggles (defaults aligned with web/js/core.js BglState)
    bool showBbox{true};
    bool showQuadtree{false};
    bool showSkybox{true};
    bool showDebugOverlay{true};
    bool bumpEnabled{true};
    bool mipmapsEnabled{true};
    bool shadowsEnabled{true};
    bool reflectionsEnabled{true};
    bool aoEnabled{true};
    bool pomEnabled{true};
    bool lensFlareEnabled{true};
    bool ssaoEnabled{true};
    bool bloomEnabled{true};
    bool occlusionEnabled{true};
    bool freeFlyCamera{false};
    bool turntable{false};
    bool dayNightCycle{false};
    bool lodEnabled{true};
    bool autoLod{false};

    // Tuning scalars
    float ssaoIntensity{0.75f};
    float bloomIntensity{0.65f};
    float aoIntensity{1.0f};
    float bumpScale{1.5f};
    float parallaxScale{0.035f};
    float lensFlareIntensity{0.75f};
    int weatherMode{0};
    float weatherIntensity{1.0f};
    float windStrength{0.3f};
    float turntableSpeed{0.35f};
    float timeOfDay{14.0f};
    float dayNightSpeed{1.0f};
    float lodBias{1.0f};
    int debugViewMode{0};

    // Camera state
    float camYaw{0.45f};
    float camPitch{0.35f};
    float camDistance{3.5f};
    float camTargetX{0.0f};
    float camTargetY{0.0f};
    float camTargetZ{0.0f};
    std::array<CameraBookmark, 9> bookmarks{};

    // Last gamepad sample
    float padLx{0.0f};
    float padLy{0.0f};
    float padRx{0.0f};
    float padRy{0.0f};
};

EngineState gState{};

} // namespace

// ============================================================================
// Exported C ABI for JavaScript / WebGPU Host
// ============================================================================
extern "C" {

void* malloc(size_t size) {
    return WasmMalloc(size);
}

void free(void* ptr) {
    WasmFree(ptr);
}

int bgl_init(int width, int height) {
    gState.width = width > 0 ? width : 1280;
    gState.height = height > 0 ? height : 720;
    gState.initialized = true;
    return 1;
}

void bgl_resize(int width, int height) {
    if (width > 0)
        gState.width = width;
    if (height > 0)
        gState.height = height;
}

void bgl_reset_scene() {
    gState.nodeCount = 0;
    gState.cameraCount = 0;
    gState.meshCount = 0;
    gState.animationCount = 0;
    gState.selectedNode = -1;
    gState.activeCamera = -1;
    gState.activeAnimation = -1;
    gState.hasBounds = false;
    gState.sceneMin[0] = gState.sceneMin[1] = gState.sceneMin[2] = -0.5f;
    gState.sceneMax[0] = gState.sceneMax[1] = gState.sceneMax[2] = 0.5f;
    gState.sceneCenter[0] = gState.sceneCenter[1] = gState.sceneCenter[2] = 0.0f;
    gState.sceneRadius = 1.0f;
}

void bgl_set_scene_bounds(float minX, float minY, float minZ, float maxX, float maxY, float maxZ) {
    if (!IsFiniteF(minX) || !IsFiniteF(minY) || !IsFiniteF(minZ) || !IsFiniteF(maxX) || !IsFiniteF(maxY) ||
        !IsFiniteF(maxZ) || minX > maxX || minY > maxY || minZ > maxZ) {
        return;
    }
    gState.sceneMin[0] = minX;
    gState.sceneMin[1] = minY;
    gState.sceneMin[2] = minZ;
    gState.sceneMax[0] = maxX;
    gState.sceneMax[1] = maxY;
    gState.sceneMax[2] = maxZ;
    gState.sceneCenter[0] = 0.5f * (minX + maxX);
    gState.sceneCenter[1] = 0.5f * (minY + maxY);
    gState.sceneCenter[2] = 0.5f * (minZ + maxZ);
    const float dx = maxX - minX;
    const float dy = maxY - minY;
    const float dz = maxZ - minZ;
    const float r = 0.5f * FastSqrt(dx * dx + dy * dy + dz * dz);
    gState.sceneRadius = r > 0.0001f ? r : 0.0001f;
    gState.hasBounds = true;
}

int bgl_load_file_buffer(const char* /*name*/, const uint8_t* data, size_t len) {
    const ByteSpan json = ExtractGltfJsonSlice(data, len);
    if (!json.ptr || json.len == 0u) {
        return 0;
    }
    gState.nodeCount = CountArrayElementsForKey(json, "\"nodes\"", 7u);
    gState.cameraCount = CountArrayElementsForKey(json, "\"cameras\"", 9u);
    gState.meshCount = CountArrayElementsForKey(json, "\"meshes\"", 8u);
    gState.animationCount = CountArrayElementsForKey(json, "\"animations\"", 12u);
    gState.selectedNode = -1;
    gState.activeCamera = -1;
    gState.activeAnimation = gState.animationCount > 0 ? 0 : -1;

    float parsedMin[3]{0.0f, 0.0f, 0.0f};
    float parsedMax[3]{0.0f, 0.0f, 0.0f};
    bool hasBounds = false;
    ExtractSceneVec3Bounds(json, parsedMin, parsedMax, hasBounds);
    if (hasBounds) {
        bgl_set_scene_bounds(parsedMin[0], parsedMin[1], parsedMin[2], parsedMax[0], parsedMax[1], parsedMax[2]);
    } else {
        gState.hasBounds = false;
        gState.sceneMin[0] = gState.sceneMin[1] = gState.sceneMin[2] = -0.5f;
        gState.sceneMax[0] = gState.sceneMax[1] = gState.sceneMax[2] = 0.5f;
        gState.sceneCenter[0] = gState.sceneCenter[1] = gState.sceneCenter[2] = 0.0f;
        gState.sceneRadius = 1.0f;
    }
    return 1;
}

void bgl_select_node(int nodeIndex) {
    if (nodeIndex >= -1 && nodeIndex < gState.nodeCount) {
        gState.selectedNode = nodeIndex;
    }
}

void bgl_clear_selection() {
    gState.selectedNode = -1;
}

int bgl_get_selected_node() {
    return gState.selectedNode;
}

// Coarse scene-AABB hit test fallback; per-node ray-AABB picking runs in web/js/scene_tools.js.
int bgl_pick_node(float x, float y, float w, float h) {
    if (!IsFiniteF(x) || !IsFiniteF(y) || !IsFiniteF(w) || !IsFiniteF(h) || gState.nodeCount <= 0 || w <= 0.0f ||
        h <= 0.0f) {
        return -1;
    }
    const float ndcX = (x / w) * 2.0f - 1.0f;
    const float ndcY = 1.0f - (y / h) * 2.0f;
    const float cy = FastCos(gState.camYaw);
    const float sy = FastSin(gState.camYaw);
    const float cp = FastCos(gState.camPitch);
    const float sp = FastSin(gState.camPitch);

    const float eye[3]{
        gState.camTargetX + gState.camDistance * cp * sy,
        gState.camTargetY + gState.camDistance * sp,
        gState.camTargetZ + gState.camDistance * cp * cy,
    };
    const float fwd[3]{-cp * sy, -sp, -cp * cy};
    const float right[3]{cy, 0.0f, -sy};
    const float up[3]{
        right[1] * fwd[2] - right[2] * fwd[1],
        right[2] * fwd[0] - right[0] * fwd[2],
        right[0] * fwd[1] - right[1] * fwd[0],
    };
    const float tanHalfFov = FastTanHalfFov45();
    const float aspect = w / h;
    float rayDir[3]{
        fwd[0] + right[0] * (ndcX * aspect * tanHalfFov) + up[0] * (ndcY * tanHalfFov),
        fwd[1] + right[1] * (ndcX * aspect * tanHalfFov) + up[1] * (ndcY * tanHalfFov),
        fwd[2] + right[2] * (ndcX * aspect * tanHalfFov) + up[2] * (ndcY * tanHalfFov),
    };
    const float len = FastSqrt(rayDir[0] * rayDir[0] + rayDir[1] * rayDir[1] + rayDir[2] * rayDir[2]);
    if (len < 1e-6f) {
        return -1;
    }
    rayDir[0] /= len;
    rayDir[1] /= len;
    rayDir[2] /= len;

    float tMin = 0.0f;
    float tMax = 1e30f;
    for (int i = 0; i < 3; ++i) {
        const float inv = AbsF(rayDir[i]) > 1e-8f ? (1.0f / rayDir[i]) : 1e8f;
        float t0 = (gState.sceneMin[i] - eye[i]) * inv;
        float t1 = (gState.sceneMax[i] - eye[i]) * inv;
        if (t0 > t1) {
            const float tmp = t0;
            t0 = t1;
            t1 = tmp;
        }
        if (t0 > tMin)
            tMin = t0;
        if (t1 < tMax)
            tMax = t1;
        if (tMax < tMin) {
            return -1;
        }
    }
    const int idx = gState.selectedNode >= 0 ? gState.selectedNode : 0;
    return idx < gState.nodeCount ? idx : -1;
}

int bgl_get_camera_count() {
    return gState.cameraCount;
}

int bgl_get_active_camera() {
    return gState.activeCamera;
}

void bgl_select_camera(int index) {
    if (index >= -1 && index < gState.cameraCount) {
        gState.activeCamera = index;
    }
}

void bgl_set_animation(int index) {
    gState.activeAnimation = (index >= 0 && index < gState.animationCount) ? index : -1;
}

void bgl_set_animation_playing(int playing) {
    gState.animationPlaying = (playing != 0);
}

void bgl_set_show_bbox(int enabled) {
    gState.showBbox = (enabled != 0);
}

void bgl_toggle_bbox() {
    gState.showBbox = !gState.showBbox;
}
void bgl_toggle_quadtree() {
    gState.showQuadtree = !gState.showQuadtree;
}
void bgl_toggle_skybox() {
    gState.showSkybox = !gState.showSkybox;
}
void bgl_toggle_debug_overlay() {
    gState.showDebugOverlay = !gState.showDebugOverlay;
}
void bgl_toggle_bump() {
    gState.bumpEnabled = !gState.bumpEnabled;
}
void bgl_toggle_mipmaps() {
    gState.mipmapsEnabled = !gState.mipmapsEnabled;
}
void bgl_toggle_shadows() {
    gState.shadowsEnabled = !gState.shadowsEnabled;
}
void bgl_toggle_reflections() {
    gState.reflectionsEnabled = !gState.reflectionsEnabled;
}
void bgl_toggle_ao() {
    gState.aoEnabled = !gState.aoEnabled;
}
void bgl_toggle_pom() {
    gState.pomEnabled = !gState.pomEnabled;
}
void bgl_toggle_lens_flare() {
    gState.lensFlareEnabled = !gState.lensFlareEnabled;
}
void bgl_toggle_ssao() {
    gState.ssaoEnabled = !gState.ssaoEnabled;
}
void bgl_toggle_bloom() {
    gState.bloomEnabled = !gState.bloomEnabled;
}
void bgl_toggle_occlusion() {
    gState.occlusionEnabled = !gState.occlusionEnabled;
}
void bgl_toggle_camera_mode() {
    gState.freeFlyCamera = !gState.freeFlyCamera;
}
void bgl_toggle_turntable() {
    gState.turntable = !gState.turntable;
}
void bgl_toggle_day_night_cycle() {
    gState.dayNightCycle = !gState.dayNightCycle;
}
void bgl_toggle_lod() {
    gState.lodEnabled = !gState.lodEnabled;
}
void bgl_toggle_auto_lod() {
    gState.autoLod = !gState.autoLod;
}

uint32_t bgl_get_state_flags() {
    uint32_t flags = 0u;
    if (gState.showBbox)
        flags |= (1u << 0u);
    if (gState.showQuadtree)
        flags |= (1u << 1u);
    if (gState.showSkybox)
        flags |= (1u << 2u);
    if (gState.showDebugOverlay)
        flags |= (1u << 3u);
    if (gState.bumpEnabled)
        flags |= (1u << 4u);
    if (gState.mipmapsEnabled)
        flags |= (1u << 5u);
    if (gState.shadowsEnabled)
        flags |= (1u << 6u);
    if (gState.reflectionsEnabled)
        flags |= (1u << 7u);
    if (gState.aoEnabled)
        flags |= (1u << 8u);
    if (gState.pomEnabled)
        flags |= (1u << 9u);
    if (gState.lensFlareEnabled)
        flags |= (1u << 10u);
    if (gState.ssaoEnabled)
        flags |= (1u << 11u);
    if (gState.bloomEnabled)
        flags |= (1u << 12u);
    if (gState.occlusionEnabled)
        flags |= (1u << 13u);
    if (gState.freeFlyCamera)
        flags |= (1u << 14u);
    if (gState.turntable)
        flags |= (1u << 15u);
    if (gState.dayNightCycle)
        flags |= (1u << 16u);
    if (gState.lodEnabled)
        flags |= (1u << 17u);
    if (gState.autoLod)
        flags |= (1u << 18u);
    return flags;
}

void bgl_set_ssao_intensity(float v) {
    if (IsFiniteF(v))
        gState.ssaoIntensity = v;
}
void bgl_set_bloom_intensity(float v) {
    if (IsFiniteF(v))
        gState.bloomIntensity = v;
}
void bgl_set_ao_intensity(float v) {
    if (IsFiniteF(v))
        gState.aoIntensity = v;
}
void bgl_set_bump_scale(float v) {
    if (IsFiniteF(v))
        gState.bumpScale = v;
}
void bgl_set_parallax_scale(float v) {
    if (IsFiniteF(v))
        gState.parallaxScale = v;
}
void bgl_set_lens_flare_intensity(float v) {
    if (IsFiniteF(v))
        gState.lensFlareIntensity = v;
}
void bgl_set_weather_mode(int mode) {
    if (mode >= 0 && mode <= 4)
        gState.weatherMode = mode;
}
void bgl_set_weather_intensity(float v) {
    if (IsFiniteF(v))
        gState.weatherIntensity = v;
}
void bgl_set_wind_strength(float v) {
    if (IsFiniteF(v))
        gState.windStrength = v;
}
void bgl_set_turntable_speed(float v) {
    if (IsFiniteF(v))
        gState.turntableSpeed = v;
}
void bgl_set_time_of_day(float v) {
    if (IsFiniteF(v))
        gState.timeOfDay = v;
}
void bgl_set_day_night_speed(float v) {
    if (IsFiniteF(v))
        gState.dayNightSpeed = v;
}
void bgl_set_lod_bias(float v) {
    if (IsFiniteF(v))
        gState.lodBias = v;
}
void bgl_set_debug_view(int mode) {
    if (mode >= 0 && mode <= 6)
        gState.debugViewMode = mode;
}

void bgl_camera_focus_selection() {
    gState.camTargetX = gState.sceneCenter[0];
    gState.camTargetY = gState.sceneCenter[1];
    gState.camTargetZ = gState.sceneCenter[2];
    const float r = gState.sceneRadius > 0.0001f ? gState.sceneRadius : 1.0f;
    gState.camDistance = r * 1.4f;
}

void bgl_camera_frame_all() {
    gState.camTargetX = gState.sceneCenter[0];
    gState.camTargetY = gState.sceneCenter[1];
    gState.camTargetZ = gState.sceneCenter[2];
    const float r = gState.sceneRadius > 0.0001f ? gState.sceneRadius : 1.0f;
    gState.camDistance = r * 2.2f;
}

void bgl_camera_set(float yaw, float pitch, float distance, float tx, float ty, float tz) {
    if (!IsFiniteF(yaw) || !IsFiniteF(pitch) || !IsFiniteF(distance) || !IsFiniteF(tx) || !IsFiniteF(ty) ||
        !IsFiniteF(tz)) {
        return;
    }
    gState.camYaw = yaw;
    gState.camPitch = ClampF(pitch, -1.45f, 1.45f);
    gState.camDistance = ClampF(distance, 0.0001f, 50000.0f);
    gState.camTargetX = tx;
    gState.camTargetY = ty;
    gState.camTargetZ = tz;
}

float bgl_get_camera_yaw() {
    return gState.camYaw;
}
float bgl_get_camera_pitch() {
    return gState.camPitch;
}
float bgl_get_camera_distance() {
    return gState.camDistance;
}

void bgl_camera_save_bookmark(int slot) {
    if (slot < 0 || slot >= static_cast<int>(gState.bookmarks.size())) {
        return;
    }
    if (!IsFiniteF(gState.camYaw) || !IsFiniteF(gState.camPitch) || !IsFiniteF(gState.camDistance) ||
        !IsFiniteF(gState.camTargetX) || !IsFiniteF(gState.camTargetY) || !IsFiniteF(gState.camTargetZ)) {
        return;
    }
    auto& bm = gState.bookmarks[static_cast<size_t>(slot)];
    bm.yaw = gState.camYaw;
    bm.pitch = gState.camPitch;
    bm.distance = gState.camDistance;
    bm.targetX = gState.camTargetX;
    bm.targetY = gState.camTargetY;
    bm.targetZ = gState.camTargetZ;
    bm.valid = true;
}

void bgl_camera_restore_bookmark(int slot) {
    if (slot < 0 || slot >= static_cast<int>(gState.bookmarks.size())) {
        return;
    }
    const auto& bm = gState.bookmarks[static_cast<size_t>(slot)];
    if (!bm.valid || !IsFiniteF(bm.yaw) || !IsFiniteF(bm.pitch) || !IsFiniteF(bm.distance) || !IsFiniteF(bm.targetX) ||
        !IsFiniteF(bm.targetY) || !IsFiniteF(bm.targetZ)) {
        return;
    }
    gState.camYaw = bm.yaw;
    gState.camPitch = bm.pitch;
    gState.camDistance = bm.distance;
    gState.camTargetX = bm.targetX;
    gState.camTargetY = bm.targetY;
    gState.camTargetZ = bm.targetZ;
}

void bgl_camera_move(float fwd, float right, float up) {
    if (!IsFiniteF(fwd) || !IsFiniteF(right) || !IsFiniteF(up)) {
        return;
    }
    const float sy = FastSin(gState.camYaw);
    const float cy = FastCos(gState.camYaw);
    if (gState.freeFlyCamera) {
        const float cp = FastCos(gState.camPitch);
        const float sp = FastSin(gState.camPitch);
        gState.camTargetX += (-cp * sy * fwd + cy * right);
        gState.camTargetY += (-sp * fwd + up);
        gState.camTargetZ += (-cp * cy * fwd - sy * right);
    } else {
        gState.camTargetX += (-sy * fwd + cy * right);
        gState.camTargetY += up;
        gState.camTargetZ += (-cy * fwd - sy * right);
    }
}

void bgl_camera_zoom(float delta) {
    if (!IsFiniteF(delta)) {
        return;
    }
    gState.camDistance = ClampF(gState.camDistance - delta * 0.5f, 0.001f, 50000.0f);
}

void bgl_camera_orbit(float dx, float dy) {
    if (!IsFiniteF(dx) || !IsFiniteF(dy)) {
        return;
    }
    gState.camYaw += dx;
    gState.camPitch = ClampF(gState.camPitch + dy, -1.45f, 1.45f);
}

void bgl_camera_pan(float dx, float dy) {
    if (!IsFiniteF(dx) || !IsFiniteF(dy)) {
        return;
    }
    const float factor = gState.camDistance * 0.25f;
    gState.camTargetX += FastCos(gState.camYaw) * dx * factor;
    gState.camTargetY += dy * factor;
    gState.camTargetZ -= FastSin(gState.camYaw) * dx * factor;
}

void bgl_gamepad_state(float lx, float ly, float rx, float ry, float /*lt*/, float /*rt*/, int a, int /*b*/, int /*x*/,
                       int y) {
    if (!IsFiniteF(lx) || !IsFiniteF(ly) || !IsFiniteF(rx) || !IsFiniteF(ry)) {
        return;
    }
    gState.padLx = lx;
    gState.padLy = ly;
    gState.padRx = rx;
    gState.padRy = ry;
    gState.camYaw += rx * 0.03f;
    gState.camPitch = ClampF(gState.camPitch - ry * 0.02f, -1.45f, 1.45f);
    if (a)
        bgl_camera_frame_all();
    if (y)
        bgl_toggle_turntable();
}

} // extern "C"
