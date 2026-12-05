/**
 * @file UiFontAtlas.cpp
 * @brief Dynamic GPU Font Atlas powered by FreeType 2 and HarfBuzz text shaping.
 */
#include "ui/font/UiFontAtlas.hpp"
#include "core/Log.hpp"
#include "rhi/Device.hpp"
#include "ui/font/UiEmbeddedFont.hpp"
#include <ft2build.h>
#include FT_FREETYPE_H
#include <algorithm>
#include <cmath>
#include <cstring>
#include <harfbuzz/hb-ft.h>
#include <harfbuzz/hb.h>
#include <utility>

namespace bgl::ui::font {

namespace {

[[nodiscard]] float SdfSegment(glm::vec2 p, glm::vec2 a, glm::vec2 b) noexcept {
    const glm::vec2 pa{p - a};
    const glm::vec2 ba{b - a};
    const float denom{glm::dot(ba, ba)};
    const float h{(denom > 1e-6f) ? std::clamp(glm::dot(pa, ba) / denom, 0.0f, 1.0f) : 0.0f};
    return glm::length(pa - ba * h);
}

[[nodiscard]] float SdfBox(glm::vec2 p, glm::vec2 halfSize) noexcept {
    const glm::vec2 d{std::abs(p.x) - halfSize.x, std::abs(p.y) - halfSize.y};
    return glm::length(glm::max(d, glm::vec2{0.0f})) + std::min(std::max(d.x, d.y), 0.0f);
}

[[nodiscard]] float EvalIconSdf(UiIcon icon, glm::vec2 uv) noexcept {
    // uv in [-1, 1] centered in 24x24 icon box
    switch (icon) {
    case UiIcon::Check:
    case UiIcon::Confirm: {
        const float d1{SdfSegment(uv, {-0.52f, 0.04f}, {-0.14f, 0.42f})};
        const float d2{SdfSegment(uv, {-0.14f, 0.42f}, {0.56f, -0.38f})};
        return std::min(d1, d2) - 0.12f;
    }
    case UiIcon::ChevronRight: {
        const float d1{SdfSegment(uv, {-0.22f, -0.46f}, {0.26f, 0.0f})};
        const float d2{SdfSegment(uv, {0.26f, 0.0f}, {-0.22f, 0.46f})};
        return std::min(d1, d2) - 0.11f;
    }
    case UiIcon::ChevronDown: {
        const float d1{SdfSegment(uv, {-0.46f, -0.22f}, {0.0f, 0.26f})};
        const float d2{SdfSegment(uv, {0.0f, 0.26f}, {0.46f, -0.22f})};
        return std::min(d1, d2) - 0.11f;
    }
    case UiIcon::Info: {
        const float ring{std::abs(glm::length(uv) - 0.68f) - 0.09f};
        const float stem{SdfSegment(uv, {0.0f, -0.05f}, {0.0f, 0.40f}) - 0.09f};
        const float dot{glm::length(uv - glm::vec2{0.0f, -0.34f}) - 0.10f};
        return std::min({ring, stem, dot});
    }
    case UiIcon::Warning: {
        const float s1{SdfSegment(uv, {0.0f, -0.66f}, {0.66f, 0.56f})};
        const float s2{SdfSegment(uv, {0.66f, 0.56f}, {-0.66f, 0.56f})};
        const float s3{SdfSegment(uv, {-0.66f, 0.56f}, {0.0f, -0.66f})};
        const float tri{std::min({s1, s2, s3}) - 0.09f};
        const float stem{SdfSegment(uv, {0.0f, -0.24f}, {0.0f, 0.14f}) - 0.08f};
        const float dot{glm::length(uv - glm::vec2{0.0f, 0.36f}) - 0.08f};
        return std::min({tri, stem, dot});
    }
    case UiIcon::Error: {
        const float ring{std::abs(glm::length(uv) - 0.68f) - 0.09f};
        const float d1{SdfSegment(uv, {-0.30f, -0.30f}, {0.30f, 0.30f}) - 0.09f};
        const float d2{SdfSegment(uv, {0.30f, -0.30f}, {-0.30f, 0.30f}) - 0.09f};
        return std::min({ring, d1, d2});
    }
    case UiIcon::Search: {
        const float circle{std::abs(glm::length(uv - glm::vec2{-0.16f, -0.16f}) - 0.38f) - 0.09f};
        const float handle{SdfSegment(uv, {0.12f, 0.12f}, {0.58f, 0.58f}) - 0.10f};
        return std::min(circle, handle);
    }
    case UiIcon::Close: {
        const float d1{SdfSegment(uv, {-0.46f, -0.46f}, {0.46f, 0.46f}) - 0.11f};
        const float d2{SdfSegment(uv, {0.46f, -0.46f}, {-0.46f, 0.46f}) - 0.11f};
        return std::min(d1, d2);
    }
    case UiIcon::Folder: {
        const float body{std::abs(SdfBox(uv - glm::vec2{0.0f, 0.12f}, {0.64f, 0.44f})) - 0.08f};
        const float tab{SdfBox(uv - glm::vec2{-0.30f, -0.42f}, {0.32f, 0.14f})};
        return std::min(body, tab);
    }
    case UiIcon::Cube: {
        const float outer{std::abs(SdfBox(uv, {0.56f, 0.56f})) - 0.08f};
        const float diag{SdfSegment(uv, {-0.56f, -0.22f}, {0.0f, 0.12f}) - 0.07f};
        const float diag2{SdfSegment(uv, {0.56f, -0.22f}, {0.0f, 0.12f}) - 0.07f};
        const float vert{SdfSegment(uv, {0.0f, 0.12f}, {0.0f, 0.56f}) - 0.07f};
        return std::min({outer, diag, diag2, vert});
    }
    case UiIcon::None:
    case UiIcon::Count:
        return 1.0f;
    }
    return 1.0f;
}

} // namespace

FontAtlas::FontAtlas() = default;

FontAtlas::~FontAtlas() {
    Cleanup();
}

FontAtlas::FontAtlas(FontAtlas&& other) noexcept
    : ftLibrary_{std::exchange(other.ftLibrary_, nullptr)}, ftFace_{std::exchange(other.ftFace_, nullptr)},
      hbFont_{std::exchange(other.hbFont_, nullptr)}, fontDataBuffer_{std::move(other.fontDataBuffer_)},
      fallbackFaces_{std::move(other.fallbackFaces_)}, fallbackBuffers_{std::move(other.fallbackBuffers_)},
      familyName_{std::move(other.familyName_)}, styleName_{std::move(other.styleName_)}, pixelSize_{other.pixelSize_},
      useSdf_{other.useSdf_}, lineHeight_{other.lineHeight_}, ascender_{other.ascender_}, descender_{other.descender_},
      atlasDim_{other.atlasDim_}, cpuAtlas_{std::move(other.cpuAtlas_)}, isDirty_{other.isDirty_},
      dirtyMinY_{other.dirtyMinY_}, dirtyMaxY_{other.dirtyMaxY_}, atlasEpoch_{other.atlasEpoch_}, packX_{other.packX_},
      packY_{other.packY_}, rowHeight_{other.rowHeight_}, whitePixelUV_{other.whitePixelUV_}, iconUvs_{other.iconUvs_},
      glyphCache_{std::move(other.glyphCache_)}, gpuTexture_{std::move(other.gpuTexture_)},
      gpuTextureView_{std::move(other.gpuTextureView_)}, gpuSampler_{std::move(other.gpuSampler_)},
      gpuGeneration_{other.gpuGeneration_} {
    other.fallbackFaces_.clear();
}

FontAtlas& FontAtlas::operator=(FontAtlas&& other) noexcept {
    if (this != &other) {
        Cleanup();
        ftLibrary_ = std::exchange(other.ftLibrary_, nullptr);
        ftFace_ = std::exchange(other.ftFace_, nullptr);
        hbFont_ = std::exchange(other.hbFont_, nullptr);
        fontDataBuffer_ = std::move(other.fontDataBuffer_);
        fallbackFaces_ = std::move(other.fallbackFaces_);
        other.fallbackFaces_.clear();
        fallbackBuffers_ = std::move(other.fallbackBuffers_);
        familyName_ = std::move(other.familyName_);
        styleName_ = std::move(other.styleName_);
        pixelSize_ = other.pixelSize_;
        useSdf_ = other.useSdf_;
        lineHeight_ = other.lineHeight_;
        ascender_ = other.ascender_;
        descender_ = other.descender_;
        atlasDim_ = other.atlasDim_;
        cpuAtlas_ = std::move(other.cpuAtlas_);
        isDirty_ = other.isDirty_;
        dirtyMinY_ = other.dirtyMinY_;
        dirtyMaxY_ = other.dirtyMaxY_;
        atlasEpoch_ = other.atlasEpoch_;
        packX_ = other.packX_;
        packY_ = other.packY_;
        rowHeight_ = other.rowHeight_;
        whitePixelUV_ = other.whitePixelUV_;
        iconUvs_ = other.iconUvs_;
        glyphCache_ = std::move(other.glyphCache_);
        gpuTexture_ = std::move(other.gpuTexture_);
        gpuTextureView_ = std::move(other.gpuTextureView_);
        gpuSampler_ = std::move(other.gpuSampler_);
        gpuGeneration_ = other.gpuGeneration_;
    }
    return *this;
}

void FontAtlas::Cleanup() noexcept {
    gpuSampler_.Reset();
    gpuTextureView_.Reset();
    gpuTexture_.Reset();
    if (hbFont_) {
        hb_font_destroy(hbFont_);
        hbFont_ = nullptr;
    }
    {
        std::scoped_lock lock{SharedFreeTypeMutex()};
        for (FT_Face fb : fallbackFaces_) {
            if (fb) {
                FT_Done_Face(fb);
            }
        }
        fallbackFaces_.clear();
        fallbackBuffers_.clear();
        if (ftFace_) {
            FT_Done_Face(ftFace_);
            ftFace_ = nullptr;
        }
    }
    ftLibrary_ = nullptr;
    familyName_.clear();
    styleName_.clear();
    glyphCache_.clear();
    cpuAtlas_.clear();
    fontDataBuffer_.clear();
    iconUvs_.fill(IconUvRect{});
    isDirty_ = false;
    dirtyMinY_ = 0;
    dirtyMaxY_ = 0;
}

core::Result<void> FontAtlas::InitializeFromMemory(std::span<const uint8_t> fontData, uint32_t pixelSize,
                                                   uint32_t atlasDim, bool useSdf, long faceIndex) {
    if (fontData.empty()) {
        return std::unexpected("Cannot initialize FontAtlas from empty byte span");
    }

    // Copy memory into owned backing storage before Cleanup() so temporary caller buffers remain valid
    // throughout the FreeType FT_Face lifetime.
    std::vector<uint8_t> ownedCopy;
    if (fontData.data() != fontDataBuffer_.data()) {
        ownedCopy.assign(fontData.begin(), fontData.end());
    } else {
        ownedCopy = std::move(fontDataBuffer_);
    }

    Cleanup();
    fontDataBuffer_ = std::move(ownedCopy);
    pixelSize_ = std::max(4u, pixelSize);
    atlasDim_ = std::clamp(atlasDim, 128u, 4096u);
    useSdf_ = useSdf;

    ftLibrary_ = SharedFreeTypeLibrary();
    if (!ftLibrary_) {
        fontDataBuffer_.clear();
        return std::unexpected("Failed to initialize FreeType 2 library");
    }

    FT_Error err{0};
    {
        std::scoped_lock lock{SharedFreeTypeMutex()};
        err = FT_New_Memory_Face(ftLibrary_, fontDataBuffer_.data(), static_cast<FT_Long>(fontDataBuffer_.size()),
                                 faceIndex, &ftFace_);
    }
    if (err) {
        Cleanup();
        return std::unexpected(std::string("FreeType failed to load font face from memory: error ") +
                               std::to_string(err));
    }

    FT_Set_Pixel_Sizes(ftFace_, 0, pixelSize_);

    hbFont_ = hb_ft_font_create_referenced(ftFace_);
    if (!hbFont_) {
        Cleanup();
        return std::unexpected("Failed to create HarfBuzz font via hb_ft_font_create_referenced");
    }

    familyName_ = (ftFace_->family_name && ftFace_->family_name[0] != '\0') ? ftFace_->family_name : "Unknown";
    styleName_ = (ftFace_->style_name && ftFace_->style_name[0] != '\0') ? ftFace_->style_name : "Regular";

    if (ftFace_->size && ftFace_->size->metrics.height > 0) {
        lineHeight_ = static_cast<float>(ftFace_->size->metrics.height) / 64.0f;
        ascender_ = static_cast<float>(ftFace_->size->metrics.ascender) / 64.0f;
        descender_ = static_cast<float>(ftFace_->size->metrics.descender) / 64.0f;
    } else {
        lineHeight_ = static_cast<float>(pixelSize_) * 1.25f;
        ascender_ = static_cast<float>(pixelSize_);
        descender_ = -static_cast<float>(pixelSize_) * 0.25f;
    }

    cpuAtlas_.assign(static_cast<size_t>(atlasDim_) * atlasDim_ * 4u, 0);

    for (uint32_t y{0}; y < 8; ++y) {
        for (uint32_t x{0}; x < 8; ++x) {
            const size_t idx{(static_cast<size_t>(y) * atlasDim_ + x) * 4u};
            cpuAtlas_[idx + 0] = 255;
            cpuAtlas_[idx + 1] = 255;
            cpuAtlas_[idx + 2] = 255;
            cpuAtlas_[idx + 3] = 255;
        }
    }
    whitePixelUV_ = glm::vec2(4.0f / static_cast<float>(atlasDim_), 4.0f / static_cast<float>(atlasDim_));

    packX_ = 10;
    packY_ = 0;
    rowHeight_ = 10;
    dirtyMinY_ = 0;
    dirtyMaxY_ = atlasDim_;
    isDirty_ = true;
    ++atlasEpoch_;

    PackBuiltInIcons();
    PrewarmAscii();

    BGL_LOG_INFO("FontAtlas initialized: '{}' ({}) size={}px, lineH={:.1f}px, atlas={}x{}", familyName_, styleName_,
                 pixelSize_, lineHeight_, atlasDim_, atlasDim_);
    return {};
}

core::Result<void> FontAtlas::InitializeFromFile(std::string_view filePath, uint32_t pixelSize, uint32_t atlasDim,
                                                 bool useSdf, long faceIndex) {
    auto bytesRes{FontLibrary::ReadFontBytes(std::filesystem::path{filePath})};
    if (!bytesRes) {
        return std::unexpected(bytesRes.error());
    }
    return InitializeFromMemory(*bytesRes, pixelSize, atlasDim, useSdf, faceIndex);
}

core::Result<void> FontAtlas::InitializeWithQuery(const FontQuery& query, uint32_t pixelSize, uint32_t atlasDim,
                                                  bool useSdf, bool allowEmbeddedFallback) {
    if (auto found{FontLibrary::Find(query)}; found) {
        if (found->isEmbedded) {
            return InitializeFromMemory(GetEmbeddedFontData(), pixelSize, atlasDim, useSdf);
        }
        if (!found->path.empty()) {
            if (auto res{InitializeFromFile(found->path, pixelSize, atlasDim, useSdf, found->faceIndex)}; res) {
                return {};
            } else if (!allowEmbeddedFallback) {
                return std::unexpected(res.error());
            }
        } else if (!allowEmbeddedFallback) {
            return std::unexpected("Resolved font has empty path");
        }
    } else if (!allowEmbeddedFallback) {
        return std::unexpected(found.error());
    }

    return InitializeFromMemory(GetEmbeddedFontData(), pixelSize, atlasDim, useSdf);
}

core::Result<void> FontAtlas::AddFallbackFromFile(std::string_view filePath, long faceIndex) {
    auto bytesRes{FontLibrary::ReadFontBytes(std::filesystem::path{filePath})};
    if (!bytesRes) {
        return std::unexpected(bytesRes.error());
    }
    return AddFallbackFromMemory(*bytesRes, faceIndex);
}

core::Result<void> FontAtlas::AddFallbackFromMemory(std::span<const uint8_t> fontData, long faceIndex) {
    if (!ftLibrary_ || !ftFace_) {
        return std::unexpected("Primary FontAtlas must be initialized before adding fallback fonts");
    }
    if (fallbackFaces_.size() >= kMaxFallbackFaces) {
        return std::unexpected("Maximum number of fallback fonts reached for this FontAtlas");
    }
    if (fontData.empty()) {
        return std::unexpected("Cannot register empty fallback font byte span");
    }

    std::vector<uint8_t> backing(fontData.begin(), fontData.end());
    FT_Face fbFace{nullptr};
    FT_Error err{0};
    {
        std::scoped_lock lock{SharedFreeTypeMutex()};
        err = FT_New_Memory_Face(ftLibrary_, backing.data(), static_cast<FT_Long>(backing.size()), faceIndex, &fbFace);
    }
    if (err || !fbFace) {
        return std::unexpected(std::string("FreeType failed to load fallback font: error ") + std::to_string(err));
    }

    FT_Set_Pixel_Sizes(fbFace, 0, pixelSize_);
    fallbackBuffers_.push_back(std::move(backing));
    fallbackFaces_.push_back(fbFace);
    return {};
}

const GlyphInfo& FontAtlas::GetGlyph(uint32_t glyphIndex) {
    const uint32_t key{glyphIndex & 0x00FFFFFFu};
    if (const auto it{glyphCache_.find(key)}; it != glyphCache_.end()) {
        return it->second;
    }

    GlyphInfo info;
    RasterizeAndPack(ftFace_, glyphIndex, key, info);
    auto [insertedIt, _] = glyphCache_.emplace(key, info);
    return insertedIt->second;
}

const GlyphInfo& FontAtlas::GetGlyphOrFallback(uint32_t primaryGlyphIndex, uint32_t utf32Codepoint,
                                               bool& usedFallback) {
    usedFallback = false;
    if (primaryGlyphIndex != 0 || utf32Codepoint == 0 || fallbackFaces_.empty()) {
        return GetGlyph(primaryGlyphIndex);
    }

    for (size_t slot{0}; slot < fallbackFaces_.size(); ++slot) {
        FT_Face fbFace = fallbackFaces_[slot];
        if (!fbFace) {
            continue;
        }
        const FT_UInt fbGlyph = FT_Get_Char_Index(fbFace, utf32Codepoint);
        if (fbGlyph == 0) {
            continue;
        }

        usedFallback = true;
        const uint32_t cacheKey =
            (static_cast<uint32_t>(slot + 1u) << 24u) | (static_cast<uint32_t>(fbGlyph) & 0x00FFFFFFu);
        if (const auto it{glyphCache_.find(cacheKey)}; it != glyphCache_.end()) {
            return it->second;
        }
        GlyphInfo info;
        RasterizeAndPack(fbFace, static_cast<uint32_t>(fbGlyph), cacheKey, info);
        auto [insertedIt, _] = glyphCache_.emplace(cacheKey, info);
        return insertedIt->second;
    }

    return GetGlyph(primaryGlyphIndex);
}

void FontAtlas::RasterizeAndPack(FT_Face face, uint32_t faceGlyphIndex, uint32_t cacheKey, GlyphInfo& info) {
    info.glyphIndex = cacheKey;
    if (!face) {
        return;
    }

    FT_Error err =
        FT_Load_Glyph(face, faceGlyphIndex, useSdf_ ? FT_LOAD_DEFAULT : (FT_LOAD_RENDER | FT_LOAD_TARGET_NORMAL));
    if (!err && useSdf_) {
        err = FT_Render_Glyph(face->glyph, FT_RENDER_MODE_SDF);
        if (err) {
            err = FT_Load_Glyph(face, faceGlyphIndex, FT_LOAD_RENDER | FT_LOAD_TARGET_NORMAL);
        }
    }
    if (err) {
        BGL_LOG_WARN("FreeType failed to render glyph index {}", faceGlyphIndex);
        info.size = glm::vec2{0.0f};
        info.uvMin = whitePixelUV_;
        info.uvMax = whitePixelUV_;
        return;
    }

    FT_GlyphSlot slot = face->glyph;
    const FT_Bitmap& bitmap = slot->bitmap;

    info.size = glm::vec2(static_cast<float>(bitmap.width), static_cast<float>(bitmap.rows));
    info.bearing = glm::vec2(static_cast<float>(slot->bitmap_left), static_cast<float>(slot->bitmap_top));
    info.advance = static_cast<float>(slot->advance.x >> 6);

    if (!bitmap.buffer || bitmap.width == 0 || bitmap.rows == 0) {
        info.uvMin = whitePixelUV_;
        info.uvMax = whitePixelUV_;
        return;
    }

    const uint32_t padding{useSdf_ ? 2u : 1u};
    const uint32_t glyphW{bitmap.width + 2u * padding};
    const uint32_t glyphH{bitmap.rows + 2u * padding};

    uint32_t nextX{packX_};
    uint32_t nextY{packY_};
    uint32_t nextRowH{rowHeight_};
    if (nextX + glyphW > atlasDim_) {
        nextX = 0;
        nextY += nextRowH;
        nextRowH = 0;
    }

    if (glyphW > atlasDim_ || nextY + glyphH > atlasDim_) {
        if (GrowAtlas()) {
            nextX = packX_;
            nextY = packY_;
            nextRowH = rowHeight_;
            if (nextX + glyphW > atlasDim_) {
                nextX = 0;
                nextY += nextRowH;
                nextRowH = 0;
            }
        }
    }

    if (glyphW > atlasDim_ || nextY + glyphH > atlasDim_) {
        BGL_LOG_ERROR("Font Atlas ({}x{}) overflowed while packing glyph index {}", atlasDim_, atlasDim_,
                      faceGlyphIndex);
        info.size = glm::vec2{0.0f};
        info.uvMin = whitePixelUV_;
        info.uvMax = whitePixelUV_;
        return;
    }

    const uint32_t targetX{nextX + padding};
    const uint32_t targetY{nextY + padding};

    for (uint32_t y{0}; y < bitmap.rows; ++y) {
        const uint32_t srcRow = (bitmap.pitch >= 0) ? y : (bitmap.rows - 1u - y);
        const size_t absPitch = static_cast<size_t>(bitmap.pitch >= 0 ? bitmap.pitch : -bitmap.pitch);
        const uint8_t* rowPtr{bitmap.buffer + static_cast<size_t>(srcRow) * absPitch};
        for (uint32_t x{0}; x < bitmap.width; ++x) {
            uint8_t alpha{0};
            if (bitmap.pixel_mode == FT_PIXEL_MODE_GRAY) {
                if (x < absPitch) {
                    alpha = rowPtr[x];
                }
            } else if (bitmap.pixel_mode == FT_PIXEL_MODE_MONO) {
                const size_t byteIdx{static_cast<size_t>(x) >> 3u};
                if (byteIdx < absPitch) {
                    alpha = ((rowPtr[byteIdx] & (0x80u >> (x & 7u))) != 0u) ? 255u : 0u;
                }
            } else if (bitmap.pixel_mode == FT_PIXEL_MODE_BGRA) {
                const size_t byteIdx{static_cast<size_t>(x) * 4u + 3u};
                if (byteIdx < absPitch) {
                    alpha = rowPtr[byteIdx];
                }
            }
            const size_t dstIdx{(static_cast<size_t>(targetY + y) * atlasDim_ + (targetX + x)) * 4u};
            cpuAtlas_[dstIdx + 0] = 255;
            cpuAtlas_[dstIdx + 1] = 255;
            cpuAtlas_[dstIdx + 2] = 255;
            cpuAtlas_[dstIdx + 3] = alpha;
        }
    }

    info.uvMin = glm::vec2(static_cast<float>(targetX) / static_cast<float>(atlasDim_),
                           static_cast<float>(targetY) / static_cast<float>(atlasDim_));
    info.uvMax = glm::vec2(static_cast<float>(targetX + bitmap.width) / static_cast<float>(atlasDim_),
                           static_cast<float>(targetY + bitmap.rows) / static_cast<float>(atlasDim_));

    packX_ = nextX + glyphW;
    packY_ = nextY;
    rowHeight_ = std::max(nextRowH, glyphH);
    MarkDirtyRows(targetY, targetY + bitmap.rows);
}

void FontAtlas::MarkDirtyRows(uint32_t yStart, uint32_t yEnd) noexcept {
    const uint32_t clampedStart{std::min(yStart, atlasDim_)};
    const uint32_t clampedEnd{std::min(yEnd, atlasDim_)};
    if (clampedEnd <= clampedStart) {
        return;
    }
    if (!isDirty_) {
        dirtyMinY_ = clampedStart;
        dirtyMaxY_ = clampedEnd;
        isDirty_ = true;
    } else {
        dirtyMinY_ = std::min(dirtyMinY_, clampedStart);
        dirtyMaxY_ = std::max(dirtyMaxY_, clampedEnd);
    }
}

bool FontAtlas::GrowAtlas() noexcept {
    if (atlasDim_ >= kMaxAtlasDim) {
        return false;
    }
    const uint32_t oldDim{atlasDim_};
    const uint32_t newDim{oldDim * 2u};
    std::vector<uint8_t> newBuf(static_cast<size_t>(newDim) * newDim * 4u, 0);
    const size_t oldRowBytes{static_cast<size_t>(oldDim) * 4u};
    const size_t newRowBytes{static_cast<size_t>(newDim) * 4u};
    for (uint32_t y{0}; y < oldDim; ++y) {
        std::memcpy(newBuf.data() + static_cast<size_t>(y) * newRowBytes,
                    cpuAtlas_.data() + static_cast<size_t>(y) * oldRowBytes, oldRowBytes);
    }

    for (auto& [_, g] : glyphCache_) {
        g.uvMin *= 0.5f;
        g.uvMax *= 0.5f;
    }
    whitePixelUV_ *= 0.5f;
    for (auto& icon : iconUvs_) {
        icon.uvMin *= 0.5f;
        icon.uvMax *= 0.5f;
    }

    cpuAtlas_ = std::move(newBuf);
    atlasDim_ = newDim;
    packX_ = 0;
    packY_ = oldDim;
    rowHeight_ = 0;

    gpuTexture_.Reset();
    gpuTextureView_.Reset();
    ++gpuGeneration_;
    ++atlasEpoch_;
    dirtyMinY_ = 0;
    dirtyMaxY_ = atlasDim_;
    isDirty_ = true;
    return true;
}

void FontAtlas::PackBuiltInIcons() {
    constexpr uint32_t kIconSize{24u};
    constexpr uint32_t kPad{1u};
    constexpr uint32_t kCell{kIconSize + 2u * kPad};

    for (uint8_t i{1}; i < static_cast<uint8_t>(UiIcon::Count); ++i) {
        const UiIcon icon{static_cast<UiIcon>(i)};
        if (packX_ + kCell > atlasDim_) {
            packX_ = 0;
            packY_ += rowHeight_;
            rowHeight_ = 0;
        }
        if (packY_ + kCell > atlasDim_) {
            if (!GrowAtlas()) {
                break;
            }
        }
        const uint32_t targetX{packX_ + kPad};
        const uint32_t targetY{packY_ + kPad};
        for (uint32_t py{0}; py < kIconSize; ++py) {
            for (uint32_t px{0}; px < kIconSize; ++px) {
                const glm::vec2 uv{(static_cast<float>(px) + 0.5f) / static_cast<float>(kIconSize) * 2.0f - 1.0f,
                                   (static_cast<float>(py) + 0.5f) / static_cast<float>(kIconSize) * 2.0f - 1.0f};
                const float sd{EvalIconSdf(icon, uv)};
                const float normalized{std::clamp(0.5f - sd * 1.8f, 0.0f, 1.0f)};
                const uint8_t alpha{static_cast<uint8_t>(std::lround(normalized * 255.0f))};
                const size_t dstIdx{(static_cast<size_t>(targetY + py) * atlasDim_ + (targetX + px)) * 4u};
                cpuAtlas_[dstIdx + 0] = 255;
                cpuAtlas_[dstIdx + 1] = 255;
                cpuAtlas_[dstIdx + 2] = 255;
                cpuAtlas_[dstIdx + 3] = alpha;
            }
        }
        const float invDim{1.0f / static_cast<float>(atlasDim_)};
        iconUvs_[i] = IconUvRect{
            .uvMin = {static_cast<float>(targetX) * invDim, static_cast<float>(targetY) * invDim},
            .uvMax = {static_cast<float>(targetX + kIconSize) * invDim,
                      static_cast<float>(targetY + kIconSize) * invDim},
        };
        packX_ += kCell;
        rowHeight_ = std::max(rowHeight_, kCell);
        MarkDirtyRows(targetY, targetY + kIconSize);
    }
}

IconUvRect FontAtlas::GetIconUV(UiIcon icon) const noexcept {
    const size_t idx{static_cast<size_t>(icon)};
    if (idx >= iconUvs_.size() || icon == UiIcon::None) {
        return IconUvRect{.uvMin = whitePixelUV_, .uvMax = whitePixelUV_};
    }
    return iconUvs_[idx];
}

void FontAtlas::PrewarmAscii() {
    if (!ftFace_) {
        return;
    }

    for (uint32_t c{32}; c <= 126; ++c) {
        const FT_UInt gIdx = FT_Get_Char_Index(ftFace_, c);
        if (gIdx != 0) {
            GetGlyph(gIdx);
        }
    }
}

void FontAtlas::SyncGPU(rhi::Device& device) {
    if (!device.IsValid() || cpuAtlas_.empty()) {
        return;
    }

    if (!gpuTexture_) {
        auto texRes{device.CreateTexture({
            .label = "FontAtlasTexture",
            .size = {atlasDim_, atlasDim_, 1},
            .mipLevelCount = 1,
            .sampleCount = 1,
            .dimension = rhi::TextureDimension::Tex2D,
            .format = rhi::Format::RGBA8Unorm,
            .usage = rhi::TextureUsage::TextureBinding | rhi::TextureUsage::CopyDst,
        })};
        if (!texRes) {
            BGL_LOG_ERROR("Failed to create GPU texture for FontAtlas ({}x{}): {}", atlasDim_, atlasDim_,
                          texRes.error());
            return;
        }
        gpuTexture_ = std::move(*texRes);

        auto viewRes = device.CreateTextureView(gpuTexture_.Get(), {
                                                                       .label = "FontAtlasView",
                                                                       .format = rhi::Format::RGBA8Unorm,
                                                                       .dimension = rhi::TextureViewDimension::View2D,
                                                                       .baseMipLevel = 0,
                                                                       .mipLevelCount = 1,
                                                                       .baseArrayLayer = 0,
                                                                       .arrayLayerCount = 1,
                                                                       .aspect = rhi::TextureAspect::All,
                                                                   });
        auto sampRes{device.CreateSampler({
            .label = "FontAtlasSampler",
            .addressModeU = rhi::AddressMode::ClampToEdge,
            .addressModeV = rhi::AddressMode::ClampToEdge,
            .addressModeW = rhi::AddressMode::ClampToEdge,
            .magFilter = rhi::FilterMode::Linear,
            .minFilter = rhi::FilterMode::Linear,
            .mipmapFilter = rhi::FilterMode::Nearest,
        })};
        if (!viewRes || !sampRes) {
            gpuSampler_.Reset();
            gpuTextureView_.Reset();
            gpuTexture_.Reset();
            return;
        }
        gpuTextureView_ = std::move(*viewRes);
        gpuSampler_ = std::move(*sampRes);

        ++gpuGeneration_;
        dirtyMinY_ = 0;
        dirtyMaxY_ = atlasDim_;
        isDirty_ = true;
    }

    if (isDirty_ && gpuTexture_ && dirtyMaxY_ > dirtyMinY_) {
        const uint32_t rowCount{dirtyMaxY_ - dirtyMinY_};
        const size_t byteOffset{static_cast<size_t>(dirtyMinY_) * atlasDim_ * 4u};
        device.WriteTexture(
            rhi::TextureWriteInfo{
                .texture = gpuTexture_.Get(),
                .mipLevel = 0,
                .origin = {0, dirtyMinY_, 0},
                .aspect = rhi::TextureAspect::All,
            },
            std::as_bytes(std::span<const uint8_t>{cpuAtlas_}.subspan(byteOffset,
                                                                      static_cast<size_t>(rowCount) * atlasDim_ * 4u)),
            rhi::TextureDataLayout{
                .offset = 0,
                .bytesPerRow = atlasDim_ * 4u,
                .rowsPerImage = rowCount,
            },
            rhi::Extent3D{atlasDim_, rowCount, 1});
        dirtyMinY_ = 0;
        dirtyMaxY_ = 0;
        isDirty_ = false;
    }
}

} // namespace bgl::ui::font
