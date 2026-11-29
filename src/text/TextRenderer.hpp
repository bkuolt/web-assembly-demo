/**
 * @file TextRenderer.hpp
 * @brief RHI 2D Batched Quad and Text Renderer with alpha blending and MSAA support.
 */
#ifndef BGL_TEXT_TEXTRENDERER_HPP
#define BGL_TEXT_TEXTRENDERER_HPP

#include "core/Types.hpp"
#include "rhi/CommandList.hpp"
#include "rhi/Handles.hpp"
#include "rhi/Types.hpp"
#include "text/FontAtlas.hpp"
#include "text/TextShaper.hpp"
#include <glm/glm.hpp>
#include <span>
#include <string_view>
#include <vector>

namespace bgl::text {

/**
 * @struct TextVertex
 * @brief 2D vertex layout for batched text and UI quads.
 */
struct TextVertex {
    glm::vec2 pos{0.0f};   ///< Location 0: Screen position (X, Y in pixels)
    glm::vec2 uv{0.0f};    ///< Location 1: UV coordinates in Font Atlas
    glm::vec4 color{1.0f}; ///< Location 2: RGBA color tint
};

/**
 * @class TextRenderer
 * @brief Batched RHI 2D text and UI renderer with orthographic projection.
 */
class TextRenderer {
public:
    TextRenderer();
    ~TextRenderer();

    TextRenderer(const TextRenderer&) = delete;
    TextRenderer& operator=(const TextRenderer&) = delete;

    /**
     * @brief Initializes RHI shaders, bind group layouts, and render pipeline.
     * @param device Active RHI device pointer.
     * @param surfaceFormat Presentation surface texture format.
     * @param sampleCount Multisample count for the presentation pass.
     * @param fontAtlas Reference to active font atlas.
     * @return Result indicating success or error string.
     */
    core::Result<void> Initialize(rhi::Device* device, rhi::Format surfaceFormat, uint32_t sampleCount,
                                  FontAtlas& fontAtlas);

    /** @brief Releases RHI pipeline, bind group, and geometry buffer resources. */
    void Shutdown() noexcept;

    void DrawRect(float x, float y, float width, float height, const glm::vec4& color);
    void DrawRectWithBorder(float x, float y, float width, float height, const glm::vec4& fillColor,
                            const glm::vec4& borderColor, float borderWidth = 1.0f);
    void DrawQuads(std::span<const TextQuad> quads);
    void DrawText(std::string_view text, float x, float y, const glm::vec4& color = glm::vec4{1.0f},
                  float scale = 1.0f);
    void DrawTextAligned(std::string_view text, float x, float y, float alignX = 0.0f,
                         const glm::vec4& color = glm::vec4{1.0f}, float scale = 1.0f);

    [[nodiscard]] glm::vec2 MeasureText(std::string_view text, float scale = 1.0f) const;
    void SetFontAtlas(FontAtlas& fontAtlas);

    /**
     * @brief Flushes batched quads and renders them in the current render pass encoder.
     */
    void Render(rhi::RenderPassEncoder& pass, uint32_t viewportWidth, uint32_t viewportHeight);

    [[nodiscard]] FontAtlas& GetFontAtlas() noexcept { return *fontAtlas_; }
    [[nodiscard]] size_t GetQueuedVertexCount() const noexcept { return vertexBatch_.size(); }
    [[nodiscard]] static std::string_view GetEmbeddedShaderSource() noexcept;

private:
    void RebuildBindGroup();
    void EnsureBuffers(size_t vertexCount, size_t indexCount);

    rhi::Device* device_{nullptr};
    rhi::Format surfaceFormat_{rhi::Format::BGRA8Unorm};
    uint32_t sampleCount_{4};
    FontAtlas* fontAtlas_{nullptr};
    uint64_t boundAtlasGeneration_{0};

    rhi::UniqueBindGroupLayout bindGroupLayout_{};
    rhi::UniqueRenderPipeline pipeline_{};
    rhi::UniqueBuffer uniformBuffer_{};
    rhi::UniqueBindGroup bindGroup_{};

    rhi::UniqueBuffer vertexBuffer_{};
    rhi::UniqueBuffer indexBuffer_{};
    size_t vertexBufferCapacity_{0};
    size_t indexBufferCapacity_{0};

    std::vector<TextVertex> vertexBatch_{};
    std::vector<uint32_t> indexBatch_{};
};

} // namespace bgl::text

#endif // BGL_TEXT_TEXTRENDERER_HPP
