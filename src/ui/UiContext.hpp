/**
 * @file UiContext.hpp
 * @brief C++23 Retained-Mode UI tree engine (`UiContext`) and copyable generational `UiWidget` handle.
 */
#ifndef BGL_UI_UICONTEXT_HPP
#define BGL_UI_UICONTEXT_HPP

#include "core/Types.hpp"
#include "rhi/CommandList.hpp"
#include "rhi/Handles.hpp"
#include "rhi/Types.hpp"
#include "ui/UiTypes.hpp"
#include "ui/font/UiFontAtlas.hpp"
#include "ui/font/UiFontLibrary.hpp"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <glm/glm.hpp>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace bgl::ui {

class UiContext;

namespace detail {
struct ContextLifetimeToken {};
} // namespace detail

/**
 * @class UiWidget
 * @brief Copyable generational handle referencing a persistent node inside a `UiContext`.
 */
class UiWidget {
public:
    UiWidget() = default;

    [[nodiscard]] bool IsValid() const noexcept;
    [[nodiscard]] explicit operator bool() const noexcept { return IsValid(); }
    [[nodiscard]] UiId Id() const noexcept { return id_; }
    [[nodiscard]] bool operator==(const UiWidget& other) const noexcept {
        return ctx_ == other.ctx_ && id_ == other.id_;
    }

    /** @brief Destroys this widget and all of its children, invalidating handles to them. */
    void Remove();
    /** @brief Destroys all child widgets while keeping this container node alive. */
    void ClearChildren();

    void SetVisible(bool visible);
    [[nodiscard]] bool IsVisible() const noexcept;
    void SetEnabled(bool enabled);
    [[nodiscard]] bool IsEnabled() const noexcept;
    void SetText(std::string_view text);
    void SetDescription(std::string_view description);
    void SetColor(const glm::vec4& color);
    void SetPosition(float x, float y);
    void SetSize(float width, float height = 0.0f);
    void SetTooltip(std::string_view tooltip);
    void SetFont(std::string_view slotName);
    void SetHoverEnabled(bool enabled);
    [[nodiscard]] bool IsHovered() const noexcept;
    [[nodiscard]] UiRect Rect() const noexcept;
    void SetStyle(const WidgetStyle& patch);
    void ResetStyle();
    void SetRange(float min, float max, float step = 0.0f);
    void SetFormat(std::string_view format);
    void SetOnClick(std::function<void()> onClick);
    void SetScrollRatio(float ratio);
    void ScrollToTop();
    void ScrollToBottom();
    void SetColumns(uint32_t columns);
    void SetSpacing(float spacing);
    void SetOpen(bool open);
    void SetCollapsible(bool collapsible);
    void SetTag(std::string_view tag);
    [[nodiscard]] UiWidget FindByTag(std::string_view tag) const;
    void Focus();
    [[nodiscard]] bool IsFocused() const noexcept;
    void SetSyncCallback(std::function<void()> callback);

    void SetBool(bool value);
    [[nodiscard]] bool GetBool() const noexcept;
    void SetFloat(float value);
    [[nodiscard]] float GetFloat() const noexcept;
    void SetVec3(const glm::vec3& value);
    [[nodiscard]] glm::vec3 GetVec3() const noexcept;
    void SetSelected(bool selected);
    [[nodiscard]] bool IsSelected() const noexcept;
    void SetExpanded(bool expanded);
    [[nodiscard]] bool IsExpanded() const noexcept;
    void SetSelectedIndex(size_t index);
    [[nodiscard]] size_t GetSelectedIndex() const noexcept;
    void SetColor3(const glm::vec3& rgb);
    [[nodiscard]] glm::vec3 GetColor3() const noexcept;
    void SetOptions(std::span<const std::string_view> options);
    void SetOptions(std::span<const char* const> options);
    void SetOptions(std::span<const std::string> options);
    void SetValues(std::span<const float> values);
    void SetProgress(float fraction, std::string_view statusText = {});
    void SetLoadingBanner(float fraction, std::string_view detailText = {}, bool isError = false, float alpha = 1.0f);

    // Child widget builders
    UiWidget AddPanel(const PanelDesc& desc);
    UiWidget AddSection(std::string_view label, bool defaultOpen = true);
    UiWidget AddSection(const SectionDesc& desc);
    UiWidget AddContainer(const ContainerDesc& desc = {});
    UiWidget AddGroup(std::string_view label = {}, bool border = true);
    UiWidget AddGroup(const GroupDesc& desc);
    UiWidget AddScrollArea(float maxHeight);
    UiWidget AddScrollArea(const ScrollAreaDesc& desc);
    UiWidget AddLabel(std::string_view text, const glm::vec4& color = glm::vec4{0.93f, 0.95f, 0.98f, 1.0f});
    UiWidget AddLabel(const LabelDesc& desc);
    UiWidget AddSeparator();
    UiWidget AddButton(const ButtonDesc& desc);
    UiWidget AddButton(std::string_view label, std::function<void()> onClick = {});
    UiWidget AddCheckbox(const CheckboxDesc& desc);
    UiWidget AddCheckbox(std::string_view label, bool& bind);
    UiWidget AddToggle(const ToggleDesc& desc);
    UiWidget AddToggle(std::string_view label, bool& bind, std::string_view description = {});
    UiWidget AddOption(const OptionDesc& desc);
    UiWidget AddOptionGroup(const OptionGroupDesc& desc);
    UiWidget AddSlider(const SliderDesc& desc);
    UiWidget AddDropdown(const DropdownDesc& desc);
    UiWidget AddColorPicker(const ColorPickerDesc& desc);
    UiWidget AddProgress(const ProgressDesc& desc = {});
    UiWidget AddSparkline(const SparklineDesc& desc);
    UiWidget AddTabs(const TabsDesc& desc = {});
    UiWidget AddTab(std::string_view label);
    UiWidget AddTextInput(const TextInputDesc& desc);
    UiWidget AddSearchBox(std::string_view placeholder, std::string& bind,
                          std::function<void(std::string_view)> onChange = {});
    UiWidget AddVec3Edit(const Vec3EditDesc& desc);
    UiWidget AddTreeNode(const TreeNodeDesc& desc);

private:
    friend class UiContext;
    UiWidget(UiContext* ctx, std::weak_ptr<detail::ContextLifetimeToken> token, UiId id) noexcept
        : ctx_{ctx}, token_{std::move(token)}, id_{id} {}

    UiContext* ctx_{nullptr};
    std::weak_ptr<detail::ContextLifetimeToken> token_{};
    UiId id_{};
};

/**
 * @class UiContext
 * @brief Persistent Retained-Mode SDF UI context with generational SlotPool, 2-pass layout,
 *        HarfBuzz text caching, dirty-flag geometry batching, frosted-glass modals, and RHI rendering.
 */
class UiContext {
public:
    UiContext();
    ~UiContext();

    UiContext(const UiContext&) = delete;
    UiContext& operator=(const UiContext&) = delete;

    /** @brief Initializes RHI pipeline (`#embed` WGSL/SPIR-V shader) and default FreeType SDF font atlas. */
    core::Result<void> Initialize(rhi::Device* device, rhi::Format surfaceFormat, uint32_t sampleCount = 1);

    /** @brief Attaches a blurred HDR scene mip view for frosted glassmorphic window/panel backgrounds. */
    void SetBackdropTextureView(rhi::TextureViewHandle view) noexcept;

    /** @brief Releases RHI pipeline, buffers, and all loaded font atlas resources. */
    void Shutdown() noexcept;

    /** @brief Destroys all retained widgets while keeping GPU pipeline, fonts, and modals intact. */
    void Clear() noexcept;

    /** @brief Advances bindings, layout (if dirty), pointer hit-testing/interactions, animations, and geometry. */
    void Update(float deltaTime, uint32_t viewportWidth, uint32_t viewportHeight, const UiInputState& input);

    /** @brief Uploads batched vertices/indices when dirty and dispatches draw calls into `pass`. */
    void Render(rhi::RenderPassEncoder& pass, uint32_t framebufferWidth = 0, uint32_t framebufferHeight = 0);

    // Top-level factories
    UiWidget CreateWindow(const WindowDesc& desc);
    UiWidget CreateWindow(std::string_view title, float x = -1.0f, float y = 16.0f, float width = 310.0f);
    UiWidget CreatePanel(const PanelDesc& desc);
    UiWidget CreateBadge(const BadgeDesc& desc);
    UiWidget CreateLoadingBanner(const LoadingBannerDesc& desc = {});
    UiWidget CreateDialog(const DialogDesc& desc);
    void CloseDialog(UiWidget& dialog);
    void ShowPrompt(std::string_view title, std::string_view message, std::string_view placeholder,
                    std::string_view initialText, std::function<void(std::string_view)> onSubmit);

    // Queued modals, toasts & persistent loading screen
    void ShowMessageBox(const MessageBoxDesc& desc);
    void ShowMessageBox(std::string_view id, std::string_view title, std::string_view message,
                        MessageBoxType type = MessageBoxType::Info, std::span<const std::string_view> buttons = {},
                        std::function<void(int)> onResult = {}, bool dimBackground = true);
    void CloseMessageBox(std::string_view id = {});
    [[nodiscard]] bool HasOpenModal() const noexcept;
    [[nodiscard]] bool HasOpenBlockingDialog() const noexcept;

    void ShowToast(const ToastDesc& desc);
    void ShowToast(std::string_view message, MessageBoxType type = MessageBoxType::Info, float durationSec = 3.0f);
    [[nodiscard]] size_t GetToastCount() const noexcept { return toasts_.size(); }
    void ShowContextMenu(float x, float y, std::span<const MenuItemDesc> items);
    void CloseContextMenu() noexcept;
    [[nodiscard]] bool HasOpenContextMenu() const noexcept { return contextMenu_.open; }

    void ShowLoadingScreen(const LoadingScreenDesc& desc);
    void ShowLoadingScreen(std::string_view title, float fraction = -1.0f, std::string_view statusText = {},
                           bool isError = false);
    void UpdateLoadingProgress(float fraction, std::string_view stageText = {}, std::string_view detailText = {});
    void FailLoadingScreen(std::string_view errorTitle, std::string_view errorDetail = {},
                           std::function<void()> onRetry = {});
    void HideLoadingScreen(bool immediate = true) noexcept;

    // Cross-platform font discovery & multi-font slots
    [[nodiscard]] static std::vector<font::FontDescriptor> DiscoverFonts();
    [[nodiscard]] std::vector<font::FontDescriptor> GetAvailableFonts() const;
    core::Result<void> LoadFont(std::string_view slotName, const font::FontQuery& query, float pixelSize = 24.0f,
                                bool allowEmbeddedFallback = false);
    core::Result<void> LoadFont(std::string_view slotName, std::string_view nameOrPath, float pixelSize = 24.0f);
    core::Result<void> LoadFontFamily(std::string_view slotName, std::string_view familyOrPath,
                                      float pixelSize = 24.0f);
    core::Result<void> LoadFontFromMemory(std::string_view slotName, std::span<const uint8_t> fontData,
                                          float pixelSize = 24.0f);
    bool SetDefaultFont(std::string_view nameOrPath, float pixelSize = 24.0f);
    [[nodiscard]] uint32_t FindFontSlot(std::string_view slotName) const noexcept;

    // Theme & diagnostics
    [[nodiscard]] UiStyle& Style() noexcept { return style_; }
    [[nodiscard]] const UiStyle& Style() const noexcept { return style_; }
    void SetHoverEffects(bool enabled) noexcept;
    [[nodiscard]] bool AreHoverEffectsEnabled() const noexcept { return style_.enableHoverEffects; }
    void SetAccentColor(const glm::vec3& rgb) noexcept;

    [[nodiscard]] bool WantsMouse() const noexcept { return wantsMouse_; }
    [[nodiscard]] bool WantsKeyboard() const noexcept;
    [[nodiscard]] bool HasFocusedTextInput() const noexcept;
    void SetClipboardCallbacks(std::function<std::string()> getClipboard,
                               std::function<void(std::string_view)> setClipboard);
    [[nodiscard]] static size_t PrevUtf8Offset(std::string_view text, size_t pos) noexcept;
    [[nodiscard]] static size_t NextUtf8Offset(std::string_view text, size_t pos) noexcept;
    [[nodiscard]] UiCursor DesiredCursor() const noexcept { return desiredCursor_; }
    [[nodiscard]] UiId FocusedWidgetId() const noexcept { return focusedWidgetId_; }
    [[nodiscard]] bool IsFocusRingVisible() const noexcept { return focusRingVisible_; }
    [[nodiscard]] float GetHoverDurationSec() const noexcept { return hoverDurationSec_; }
    [[nodiscard]] bool ValidateInvariants() const noexcept;
    void BringToFront(UiId rootId);
    [[nodiscard]] size_t GetVertexCount() const noexcept { return vertices_.size(); }
    [[nodiscard]] size_t GetIndexCount() const noexcept { return indices_.size(); }
    [[nodiscard]] size_t GetDrawCommandCount() const noexcept { return drawCmds_.size(); }
    [[nodiscard]] size_t GetNodeCount() const noexcept { return activeNodeCount_; }
    [[nodiscard]] uint64_t GetRebuildCount() const noexcept { return rebuildCount_; }
    [[nodiscard]] uint64_t GetShaperCacheHits() const noexcept { return shaperCacheHits_; }
    [[nodiscard]] uint64_t GetShaperCacheMisses() const noexcept { return shaperCacheMisses_; }
    [[nodiscard]] UiRect GetNodeRect(UiId id) const noexcept;
    [[nodiscard]] bool HasNode(UiId id) const noexcept { return GetNode(id) != nullptr; }
    [[nodiscard]] UiWidget GetWidget(UiId id) noexcept { return Wrap(id); }
    [[nodiscard]] bool IsInitialized() const noexcept { return gpuInitialized_; }
    [[nodiscard]] bool IsSdfFontReady() const noexcept;
    [[nodiscard]] static std::string_view GetEmbeddedShaderSource() noexcept;

    [[nodiscard]] static glm::vec3 RgbToHsv(const glm::vec3& rgb) noexcept;
    [[nodiscard]] static glm::vec3 HsvToRgb(const glm::vec3& hsv) noexcept;
    [[nodiscard]] static std::string_view SplitDisplayLabel(std::string_view label) noexcept;

private:
    friend class UiWidget;

    struct NodeSlot {
        UiNode node{};
        uint32_t generation{1u};
        bool alive{false};
    };

    struct FontSlot {
        std::string name{};
        std::unique_ptr<font::FontAtlas> atlas{};
        float basePixelSize{24.0f};
        rhi::UniqueBindGroup bindGroup{};
        uint64_t boundGeneration{0};
        uint64_t knownAtlasEpoch{0};
        uint32_t boldSlot{0};
        uint32_t italicSlot{0};
        bool ready{false};
    };

    struct ShaperCacheKey {
        uint64_t atlasEpoch{0};
        uint32_t fontSlot{0};
        uint64_t textHash{0};
        uint32_t maxWidthBits{0};
        uint32_t scaleBits{0};
        uint32_t styleFlags{0};
        bool operator==(const ShaperCacheKey&) const noexcept = default;
    };

    struct ShaperCacheEntry {
        ShaperCacheKey key{};
        std::string source{};
        font::TextLayout layout{};
        uint64_t lastUsedTick{0};
    };

    struct QueuedMessageBox {
        std::string idKey{};
        std::string title{};
        std::string message{};
        std::string details{};
        bool detailsOpen{false};
        float detailsScrollOffset{0.0f};
        MessageBoxType type{MessageBoxType::Info};
        std::vector<std::string> buttons{};
        int defaultButtonIndex{0};
        int cancelButtonIndex{-1};
        std::string dontAskAgainLabel{};
        bool* dontAskAgainBind{nullptr};
        bool dontAskAgainChecked{false};
        std::function<void(int)> callback{};
        bool dimBackground{true};
        float maxWidth{480.0f};
        std::vector<float> buttonHoverMix{};
        int hoveredButton{-1};
    };

    struct QueuedToast {
        std::string message{};
        MessageBoxType type{MessageBoxType::Info};
        float durationSec{3.0f};
        float ageSec{0.0f};
        bool dismissible{true};
        UiRect cardRect{};
    };
    static constexpr size_t kMaxToasts{4};

    struct PersistentLoadingState {
        bool active{false};
        LoadingMode mode{LoadingMode::FullscreenModal};
        std::string title{};
        std::string stageText{};
        float fraction{-1.0f};
        float visualFraction{0.0f};
        std::string status{};
        bool showEta{false};
        bool cancelable{false};
        std::function<void()> onCancel{};
        std::function<void()> onRetry{};
        bool isError{false};
        bool autoFadeOnComplete{false};
        bool fadingOut{false};
        float alpha{1.0f};
        float elapsedSec{0.0f};
        UiRect cardRect{};
        UiRect actionBtnRect{};
        bool actionBtnHovered{false};
        float actionBtnHoverMix{0.0f};
    };

    struct DrawCommand {
        uint32_t firstIndex{0};
        uint32_t indexCount{0};
        uint32_t fontSlot{0};
        bool hasScissor{false};
        UiRect scissorRect{};
    };

    struct ModalLayout {
        UiRect cardRect{};
        std::vector<std::string> bodyLines{};
        std::vector<std::string> detailsLines{};
        UiRect detailsToggleRect{};
        UiRect detailsBoxRect{};
        UiRect dontAskRect{};
        std::vector<std::string_view> resolvedButtons{};
        std::vector<UiRect> buttonRects{};
    };

    template <typename Self>
    [[nodiscard]] auto GetNode(this Self&& self, UiId id) noexcept
        -> std::conditional_t<std::is_const_v<std::remove_reference_t<Self>>, const UiNode*, UiNode*> {
        using Ptr = std::conditional_t<std::is_const_v<std::remove_reference_t<Self>>, const UiNode*, UiNode*>;
        if (!id.IsValid() || id.index >= self.nodes_.size()) {
            return Ptr{nullptr};
        }
        auto& slot{self.nodes_[id.index]};
        if (!slot.alive || slot.generation != id.generation) {
            return Ptr{nullptr};
        }
        return &slot.node;
    }

    // Tree management (UiTree.cpp)
    UiId AllocateNode(UiNodeKind kind, NodePayload payload, UiId parentId);
    void AppendChild(UiId parentId, UiId childId);
    void DestroyNode(UiId id);
    void DestroyChildren(UiId parentId);
    void ClearActiveRefsFor(UiId id) noexcept;
    void MarkDirty(UiId id, UiDirtyFlags flags) noexcept;
    void MarkAllTextDirty() noexcept;
    [[nodiscard]] UiWidget Wrap(UiId id) noexcept;

    // Layout & text shaping (UiLayout.cpp)
    void ComputeLayout();
    void LayoutTopLevel(UiNode& node);
    float MeasureAndPlaceChild(UiId id, float x, float y, float availWidth, uint32_t parentFontSlot,
                               bool parentEnabled);
    float LayoutVerticalChildren(UiId parentId, float startX, float startY, float availWidth, float spacing,
                                 uint32_t parentFontSlot, bool parentEnabled);
    float LayoutContainerChildren(UiNode& container, float innerX, float innerY, float innerW);
    float MeasureTextWidth(std::string_view text, uint32_t fontSlot, float scale);
    std::string EllipsizeText(std::string_view text, float maxWidth, uint32_t fontSlot, float scale);
    void EnsureShapedText(CachedText& cache, std::string_view text, uint32_t fontSlot, float maxWidth, float scale,
                          const TextStyle& style = {});
    void EnsureNodeTextCaches(UiNode& node, float maxTextWidth);
    void UpdateSliderTextCaches(UiNode& node, SliderData& sl);
    void ShiftSubtree(UiId subId, float dx, float dy) noexcept;
    [[nodiscard]] ModalLayout ComputeModalLayout(const QueuedMessageBox& modal);

    // Input, bindings & animations (UiInput.cpp)
    void SyncBindings();
    void ProcessInput(const UiInputState& input);
    bool ProcessModalInput(const UiInputState& input);
    bool ProcessLoadingScreenInput(const UiInputState& input);
    bool ProcessToastInput(const UiInputState& input);
    bool ProcessContextMenuInput(const UiInputState& input);
    bool ProcessDropdownPopupInput(const UiInputState& input);
    bool ProcessColorPopupInput(const UiInputState& input);
    UiId HitTestNode(UiId id, float mx, float my, const UiRect& clipRect, bool hasClip);
    void ClearHoverRecursive(UiId id) noexcept;
    void HandleNodePointer(UiId id, const UiInputState& input);
    void ApplySliderValue(UiId id, SliderData& sl, float nextVal);
    void ProcessKeyboardNavigation(const UiInputState& input);
    void TickAnimations(float deltaTime);

    // Geometry building (UiBuilder.cpp, UiBuilderWidgets.cpp & UiOverlays.cpp)
    void RebuildGeometry();
    void EmitNodeTree(UiId id, bool hasClip, const UiRect& clipRect);
    void EmitNodeSelf(const UiNode& node);
    void EmitFocusRing();
    void EmitContextMenu();
    void EmitDropdownPopup();
    void EmitColorPickerPopup();
    void EmitModalOverlay();
    void EmitLoadingScreenOverlay();
    void EmitLoadingBannerNode(const UiNode& node);
    void EmitWindowNode(const UiNode& node, bool dimmed);
    void EmitDialogNode(const UiNode& node, bool dimmed);
    void EmitPanelNode(const UiNode& node, float glow, bool dimmed);
    void EmitSectionNode(const UiNode& node);
    void EmitContainerNode(const UiNode& node, float glow);
    void EmitGroupNode(const UiNode& node, float glow, bool dimmed);
    void EmitScrollAreaNode(const UiNode& node);
    void EmitLabelNode(const UiNode& node, bool dimmed);
    void EmitSeparatorNode(const UiNode& node);
    void EmitButtonNode(const UiNode& node, bool dimmed);
    void EmitCheckboxNode(const UiNode& node, bool dimmed);
    void EmitOptionNode(const UiNode& node, float glow, bool dimmed);
    void EmitSliderNode(const UiNode& node, bool dimmed);
    void EmitDropdownNode(const UiNode& node, bool dimmed);
    void EmitColorPickerNode(const UiNode& node, bool dimmed);
    void EmitToggleNode(const UiNode& node, float glow, bool dimmed);
    void EmitOptionGroupNode(const UiNode& node, bool dimmed);
    void EmitProgressNode(const UiNode& node, bool dimmed);
    void EmitSparklineNode(const UiNode& node, bool dimmed);
    void EmitTabBarNode(const UiNode& node, bool dimmed);
    void EmitTextInputNode(const UiNode& node, float glow, bool dimmed);
    void EmitVec3EditNode(const UiNode& node, bool dimmed);
    void EmitTreeNode(const UiNode& node, bool dimmed);
    void EmitToastOverlays();
    void EmitTooltipOverlay();
    [[nodiscard]] static float ComputeToastAlpha(const QueuedToast& toast) noexcept;

    void SetActiveBatchFont(uint32_t fontSlot, bool hasScissor, const UiRect& scissorRect);
    void FlushDrawCommand(bool hasScissor, const UiRect& scissorRect);
    void FlushOverlayBatch();

    void EmitQuad(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, float x, float y, float w, float h,
                  const glm::vec2& uvMin, const glm::vec2& uvMax, const glm::vec4& color, float isSdf,
                  const glm::vec4& sdfRect = glm::vec4{0.0f}, const glm::vec4& auxColor = glm::vec4{0.0f}) const;
    void EmitRect(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, float x, float y, float w, float h,
                  const glm::vec4& color) const;
    void EmitRoundedBox(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, float x, float y, float w, float h,
                        float radius, const glm::vec4& fill, const glm::vec4& border, float borderWidth = 1.0f,
                        bool frostedGlass = false) const;
    void EmitShadowBox(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, float x, float y, float w, float h,
                       float radius, float blurRadius, const glm::vec4& shadowColor) const;
    void EmitPanelCard(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, const UiRect& rect, float radius,
                       const glm::vec4& bg, const glm::vec4& border, bool frosted = true,
                       float borderWidth = 1.0f) const;
    void EmitHoverHighlight(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, const UiRect& rect,
                            float hoverMix, float radius) const;
    void EmitProgressTrack(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, const UiRect& trackRect,
                           float fraction, const glm::vec4& accentColor, float alpha = 1.0f,
                           float hoverMix = 0.0f) const;
    void EmitLineSegment(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, const glm::vec2& a,
                         const glm::vec2& b, float thickness, const glm::vec4& color) const;
    void EmitCachedText(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, const CachedText& cache, float x,
                        float y, const glm::vec4& color, bool dimmed = false,
                        const glm::vec4& outlineColor = glm::vec4{0.0f}, float outlineWidth = 0.0f);
    void EmitIcon(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, font::UiIcon icon, float x, float y,
                  float size, const glm::vec4& color, uint32_t fontSlot = 0) const;
    void EmitTextImmediate(std::vector<UiVertex>& verts, std::vector<uint32_t>& idxs, std::string_view text, float x,
                           float y, const glm::vec4& color, float scale);

    // Font & GPU backend (UiGpu.cpp)
    void EnsureDefaultFontSlot();
    [[nodiscard]] FontSlot& FontSlotAt(uint32_t idx) noexcept;
    [[nodiscard]] const FontSlot& FontSlotAt(uint32_t idx) const noexcept;
    [[nodiscard]] float EffectiveTextScale(uint32_t fontSlot, float relativeScale) const noexcept;
    [[nodiscard]] glm::vec4 GetMessageAccentColor(MessageBoxType type) const noexcept;
    [[nodiscard]] UiRect ComputeAnchorRect(Anchor anchor, float x, float y, float w, float h) const noexcept;
    [[nodiscard]] UiRect ComputeDropdownPopupRect(const UiNode& node, const DropdownData& dd) const noexcept;
    [[nodiscard]] UiRect ComputeColorPopupRect(const ColorPickerData& cp) const noexcept;
    core::Result<void> ApplyLoadedFontSlot(std::string_view slotName, std::unique_ptr<font::FontAtlas> newAtlas,
                                           uint32_t clampedPx);
    void EnsureGpuBuffers(size_t vertexCount, size_t indexCount);
    void ReleaseDynamicBuffers() noexcept;
    void SyncFontBindGroup(FontSlot& slot);
    void RebuildAllFontBindGroups();

    std::shared_ptr<detail::ContextLifetimeToken> lifetimeToken_{};

    // GPU resources
    rhi::Device* device_{nullptr};
    rhi::Format surfaceFormat_{rhi::Format::BGRA8Unorm};
    uint32_t sampleCount_{1};
    bool gpuInitialized_{false};

    std::vector<FontSlot> fontSlots_{};
    rhi::UniqueBindGroupLayout bindGroupLayout_{};
    rhi::UniqueRenderPipeline pipeline_{};
    rhi::UniqueBuffer uniformBuffer_{};
    rhi::UniqueSampler backdropSampler_{};
    rhi::UniqueTexture fallbackBackdropTexture_{};
    rhi::UniqueTextureView fallbackBackdropView_{};
    rhi::TextureViewHandle currentBackdropView_{};
    rhi::UniqueBuffer vertexBuffer_{};
    rhi::UniqueBuffer indexBuffer_{};
    size_t vertexCapacity_{0};
    size_t indexCapacity_{0};
    size_t vertexBufferBytes_{0};
    size_t indexBufferBytes_{0};

    // Retained tree storage
    std::vector<NodeSlot> nodes_{};
    std::vector<uint32_t> freeIndices_{};
    std::vector<UiId> topLevelRoots_{}; ///< Windows, standalone panels, badges, loading banners in Z-order
    size_t activeNodeCount_{0};

    // Cached geometry batches
    std::vector<UiVertex> vertices_{};
    std::vector<uint32_t> indices_{};
    std::vector<UiVertex> overlayVertices_{};
    std::vector<uint32_t> overlayIndices_{};
    std::vector<DrawCommand> drawCmds_{};
    uint32_t batchStartIndex_{0};
    uint32_t batchFontSlot_{0};

    // Frame & interaction state
    UiInputState input_{};
    UiStyle style_{};
    uint32_t viewportWidth_{1280};
    uint32_t viewportHeight_{720};
    float frameDeltaTime_{0.016f};
    float timeSec_{0.0f};
    bool wantsMouse_{false};

    bool layoutDirty_{true};
    bool geometryDirty_{true};
    bool gpuDirty_{true};
    uint64_t rebuildCount_{0};
    uint64_t atlasEpoch_{1};
    uint64_t shaperCacheHits_{0};
    uint64_t shaperCacheMisses_{0};
    uint64_t shaperUseTick_{0};
    std::vector<ShaperCacheEntry> shaperCache_{};
    static constexpr size_t kMaxShaperCacheEntries{1024};

    UiId hoveredId_{};
    UiId tooltipCandidateId_{};
    float hoverDurationSec_{0.0f};
    UiId focusedWidgetId_{};
    bool focusRingVisible_{false};
    float caretBlinkTimer_{0.0f};
    bool caretVisible_{true};
    std::function<std::string()> getClipboard_{};
    std::function<void(std::string_view)> setClipboard_{};
    UiId activeDragWindowId_{};
    UiId activeResizePanelId_{};
    glm::vec2 dragStartMouse_{0.0f};
    glm::vec2 dragStartOffset_{0.0f};
    glm::vec2 resizeStartSize_{0.0f};
    UiCursor desiredCursor_{UiCursor::Arrow};
    UiId activeButtonId_{};
    UiId activeSliderId_{};
    UiId activeVec3Id_{};
    int activeVec3Axis_{-1};
    UiId activeScrollbarId_{};
    UiId activeDropdownScrollId_{};
    UiId activeColorSvId_{};
    UiId activeColorHueId_{};
    UiId openDropdownId_{};
    UiId openColorId_{};
    int activeModalPressedBtn_{-1};

    std::vector<QueuedMessageBox> modalQueue_{};
    std::vector<QueuedToast> toasts_{};
    PersistentLoadingState loadingState_{};
    ContextMenuState contextMenu_{};
};

} // namespace bgl::ui

#endif // BGL_UI_UICONTEXT_HPP
