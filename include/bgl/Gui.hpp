/**
 * @file Gui.hpp
 * @brief Persistent retained-mode SDF GUI SDK (`bgl::gui::Widget`), font discovery, modals, and loading screens.
 */
#ifndef BGL_PUBLIC_GUI_HPP
#define BGL_PUBLIC_GUI_HPP

#include "bgl/Types.hpp"
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bgl::gui {

namespace detail {
struct GuiAnchor;
struct GuiAccess;
} // namespace detail

/**
 * @enum MessageType
 * @brief Visual severity category for modal message boxes.
 */
enum class MessageType : uint8_t {
    Info = 0,    ///< Informational dialog with accent styling.
    Warning = 1, ///< Warning dialog with amber accent.
    Error = 2,   ///< Critical error dialog with red accent.
    Confirm = 3, ///< Confirmation dialog prompting user action.
};

/**
 * @enum Anchor
 * @brief Viewport docking anchor for top-level windows and standalone panels.
 */
enum class Anchor : uint8_t {
    Custom = 0,      ///< Explicit screen coordinates (`x < 0` auto-docks top-right).
    TopLeft = 1,     ///< Docked near the top-left viewport corner.
    TopRight = 2,    ///< Docked near the top-right viewport corner.
    BottomLeft = 3,  ///< Docked near the bottom-left viewport corner.
    BottomRight = 4, ///< Docked near the bottom-right viewport corner.
    Center = 5,      ///< Centered inside the viewport.
};

/**
 * @enum TextAlign
 * @brief Horizontal text alignment within a label or widget box.
 */
enum class TextAlign : uint8_t {
    Left = 0,   ///< Left-aligned text.
    Center = 1, ///< Horizontally centered text.
    Right = 2,  ///< Right-aligned text.
};

/**
 * @enum Align
 * @brief Cross-axis child alignment inside containers.
 */
enum class Align : uint8_t {
    Start = 0,   ///< Align to start edge.
    Center = 1,  ///< Center along cross-axis.
    End = 2,     ///< Align to end edge.
    Stretch = 3, ///< Stretch to fill available cross-axis space.
};

/**
 * @enum ToggleStyle
 * @brief Visual presentation mode for toggle widgets.
 */
enum class ToggleStyle : uint8_t {
    PillSwitch = 0,   ///< Standard pill switch on the right.
    CheckBox = 1,     ///< Compact checkbox square.
    CardToggle = 2,   ///< Full clickable card with accent highlight.
    ButtonToggle = 3, ///< Segmented toggle button appearance.
};

/**
 * @enum Icon
 * @brief Built-in vector SDF icons available for widgets and dialogs.
 */
enum class Icon : uint8_t {
    None = 0,
    Check,
    ChevronRight,
    ChevronDown,
    Info,
    Warning,
    Error,
    Confirm,
    Search,
    Close,
    Folder,
    Cube,
};

/**
 * @struct WidgetStyle
 * @brief Per-widget sparse style patch; only set `std::optional` fields override theme defaults.
 */
struct WidgetStyle {
    std::optional<glm::vec4> backgroundColor{}; ///< Override background fill RGBA.
    std::optional<glm::vec4> hoverColor{};      ///< Override hover highlight RGBA.
    std::optional<glm::vec4> activeColor{};     ///< Override active/pressed RGBA.
    std::optional<glm::vec4> borderColor{};     ///< Override border RGBA.
    std::optional<glm::vec4> textColor{};       ///< Override text RGBA.
    std::optional<glm::vec4> accentColor{};     ///< Override accent RGBA.
    std::optional<float> borderWidth{};         ///< Override border thickness in pixels.
    std::optional<float> cornerRadius{};        ///< Override corner radius in pixels.
    std::optional<float> padding{};             ///< Override inner padding in pixels.
    std::optional<float> fontSizeScale{};       ///< Override relative font scale.
    std::optional<float> opacity{};             ///< Override widget opacity `[0, 1]`.
    std::optional<TextAlign> textAlign{};       ///< Override text alignment.
    std::optional<bool> frosted{};              ///< Override frosted glass backdrop blur.
    std::optional<bool> hoverEffects{};         ///< Override hover animation enabled state.
    std::optional<float> minWidth{};            ///< Minimum widget width in pixels.
    std::optional<float> minHeight{};           ///< Minimum widget height in pixels.
};

/**
 * @struct TextStyle
 * @brief Typography, wrapping, alignment, rich-text, and outline options for labels.
 */
struct TextStyle {
    TextAlign align{TextAlign::Left}; ///< Horizontal text alignment.
    bool wordWrap{false};             ///< Enables word-wrapping to the available width.
    uint32_t maxLines{0};             ///< Maximum wrapped lines (`0` = unlimited).
    float lineHeightScale{1.0f};      ///< Line height multiplier.
    float letterSpacing{0.0f};        ///< Extra horizontal spacing between glyphs in pixels.
    bool richText{false};             ///< Enables `<b>`, `<i>`, and `<#RRGGBB>` inline markup.
    glm::vec4 outlineColor{0.0f};     ///< Optional SDF outline RGBA color (`alpha <= 0` disables).
    float outlineWidth{0.0f};         ///< Optional SDF outline width in pixels.
};

/**
 * @struct LabelDesc
 * @brief Configuration for a styled text label widget.
 */
struct LabelDesc {
    std::string text{};                         ///< Label text content.
    glm::vec4 color{0.93f, 0.95f, 0.98f, 1.0f}; ///< Base RGBA text color.
    TextStyle style{};                          ///< Typography and outline style options.
    bool visible{true};                         ///< Initial visibility state.
};

/**
 * @struct FontInfo
 * @brief Metadata describing an installed system or workspace font face.
 */
struct FontInfo {
    std::string family{};    ///< Typographic family name (e.g., "Liberation Sans").
    std::string style{};     ///< Style name (e.g., "Regular", "Bold", "Italic").
    std::string path{};      ///< Filesystem path to the font file (empty for built-in embedded fallback).
    bool isMonospace{false}; ///< True when the face has fixed-advance glyphs.
    bool isBold{false};      ///< True when FreeType marks the face bold.
    bool isItalic{false};    ///< True when FreeType marks the face italic/oblique.
    bool isEmbedded{false};  ///< True for the built-in zero-dependency Liberation Mono fallback.
};

/**
 * @struct WindowDesc
 * @brief Configuration for creating a top-level draggable frosted-glass window.
 */
struct WindowDesc {
    std::string title{};           ///< Window title bar caption.
    float x{-1.0f};                ///< Horizontal position in pixels (`< 0` auto-docks top-right).
    float y{16.0f};                ///< Vertical position in pixels.
    float width{310.0f};           ///< Window width in logical pixels.
    Anchor anchor{Anchor::Custom}; ///< Viewport docking mode.
    bool draggable{true};          ///< Enables dragging via the window title bar.
    bool visible{true};            ///< Initial visibility state.
};

/**
 * @struct PanelDesc
 * @brief Configuration for a standalone or nested frosted-glass panel card.
 */
struct PanelDesc {
    std::string title{};           ///< Optional header caption.
    float x{0.0f};                 ///< Top-left X coordinate (used for standalone `CreatePanel()`).
    float y{0.0f};                 ///< Top-left Y coordinate (used for standalone `CreatePanel()`).
    float width{280.0f};           ///< Panel width in pixels (standalone).
    float height{0.0f};            ///< Minimum panel height (`0` auto-fits content).
    Anchor anchor{Anchor::Custom}; ///< Viewport docking mode (standalone).
    bool collapsible{false};       ///< Enables click-to-collapse header toggle.
    bool open{true};               ///< Initial expanded state when collapsible.
    bool frosted{true};            ///< Enables HDR backdrop glassmorphism blur.
    bool showShadow{true};         ///< Draws soft drop shadow behind panel.
    bool hoverable{true};          ///< Enables subtle rim highlight on hover.
    bool resizable{false};         ///< Enables bottom-right resize drag handle.
    bool accentBar{false};         ///< Draws a subtle top accent bar on the panel.
    bool visible{true};            ///< Initial visibility state.
};

/**
 * @struct GroupDesc
 * @brief Configuration for a bordered or collapsible widget group.
 */
struct GroupDesc {
    std::string label{};     ///< Optional group header caption.
    bool border{true};       ///< Draws subtle group border when true.
    bool collapsible{false}; ///< Enables click-to-collapse header toggle.
    bool open{true};         ///< Initial expanded state when collapsible.
    bool visible{true};      ///< Initial visibility state.
};

/**
 * @struct ContainerDesc
 * @brief Configuration for a vertical stack or multi-column horizontal grid container.
 */
struct ContainerDesc {
    bool horizontal{false};     ///< Arranges children side-by-side when true.
    uint32_t columns{2};        ///< Column count for horizontal wrapping (`0` = auto-wrap).
    float spacing{6.0f};        ///< Inter-widget spacing in logical pixels.
    float padding{6.0f};        ///< Inner container padding in logical pixels.
    float itemWidth{0.0f};      ///< Explicit child column width (`0` = auto-divide).
    Align align{Align::Start};  ///< Cross-axis child alignment.
    bool wrap{false};           ///< Enables flow-wrapping when `horizontal && columns == 0`.
    bool showBackground{false}; ///< Draws subtle card background behind children.
    bool showBorder{false};     ///< Draws subtle card border around container.
    bool hoverable{false};      ///< Enables border glow when container is hovered.
    bool visible{true};         ///< Initial visibility state.
};

/**
 * @struct ButtonDesc
 * @brief Configuration for a clickable button widget.
 */
struct ButtonDesc {
    std::string label{};             ///< Button caption.
    std::function<void()> onClick{}; ///< Callback invoked on click.
    std::string tooltip{};           ///< Optional hover tooltip text.
    bool enabled{true};              ///< Initial enabled state.
    bool visible{true};              ///< Initial visibility state.
};

/**
 * @struct CheckboxDesc
 * @brief Configuration for a boolean checkbox widget.
 */
struct CheckboxDesc {
    std::string label{};                  ///< Caption next to the checkbox.
    bool value{false};                    ///< Initial boolean value (ignored when `bind != nullptr`).
    bool* bind{nullptr};                  ///< Optional external boolean synced bidirectionally.
    std::function<void(bool)> onChange{}; ///< Callback invoked when toggled by the user.
    std::string tooltip{};                ///< Optional hover tooltip text.
    bool enabled{true};                   ///< Initial enabled state.
    bool visible{true};                   ///< Initial visibility state.
};

/**
 * @struct ToggleDesc
 * @brief Configuration for an animated pill-switch toggle card.
 */
struct ToggleDesc {
    std::string label{};                        ///< Primary switch title.
    std::string description{};                  ///< Optional muted subtitle underneath the title.
    bool value{false};                          ///< Initial boolean value (ignored when `bind != nullptr`).
    bool* bind{nullptr};                        ///< Optional external boolean synced bidirectionally.
    std::function<void(bool)> onChange{};       ///< Callback invoked when toggled by the user.
    std::string tooltip{};                      ///< Optional hover tooltip text.
    ToggleStyle style{ToggleStyle::PillSwitch}; ///< Visual toggle presentation mode.
    Icon icon{Icon::None};                      ///< Optional icon rendered next to label.
    glm::vec4 onColor{0.0f};                    ///< Custom active color (`alpha <= 0` uses theme accent).
    glm::vec4 offColor{0.0f};                   ///< Custom inactive color (`alpha <= 0` uses theme track).
    bool enabled{true};                         ///< Initial enabled state.
    bool visible{true};                         ///< Initial visibility state.
};

/**
 * @struct OptionDesc
 * @brief Configuration for a single clickable radio option row.
 */
struct OptionDesc {
    std::string label{};              ///< Option caption.
    bool selected{false};             ///< Highlights radio dot as active when true.
    std::function<void()> onSelect{}; ///< Callback invoked on click.
    std::string tooltip{};            ///< Optional hover tooltip text.
    bool enabled{true};               ///< Initial enabled state.
    bool visible{true};               ///< Initial visibility state.
};

/**
 * @struct OptionGroupDesc
 * @brief Configuration for a vertical radio list or horizontal segmented bar.
 */
struct OptionGroupDesc {
    std::string label{};                    ///< Group header caption.
    std::vector<std::string> options{};     ///< Option labels.
    size_t selectedIndex{0};                ///< Initial zero-based selection index.
    size_t* bind{nullptr};                  ///< Optional external index synced bidirectionally.
    bool horizontal{false};                 ///< Horizontal segmented bar when true; vertical radio rows when false.
    bool allowDeselect{false};              ///< Allows clicking the active option to deselect (`npos`).
    bool multiSelect{false};                ///< Allows toggling multiple options simultaneously.
    std::function<void(size_t)> onChange{}; ///< Callback invoked when selection changes.
    std::string tooltip{};                  ///< Optional hover tooltip text.
    bool enabled{true};                     ///< Initial enabled state.
    bool visible{true};                     ///< Initial visibility state.
};

/**
 * @struct SliderDesc
 * @brief Configuration for a continuous or stepped horizontal float slider.
 */
struct SliderDesc {
    std::string label{};                   ///< Descriptive caption.
    float min{0.0f};                       ///< Minimum slider value.
    float max{1.0f};                       ///< Maximum slider value.
    float step{0.0f};                      ///< Optional snap increment (`<= 0` for continuous).
    float value{0.0f};                     ///< Initial value (ignored when `bind != nullptr`).
    std::optional<float> defaultValue{};   ///< Optional value restored on double-click.
    float* bind{nullptr};                  ///< Optional external scalar synced bidirectionally.
    std::string format{"{:.2f}"};          ///< Format string for the value readout (e.g., `"{:.2f}"`).
    std::function<void(float)> onChange{}; ///< Callback invoked while dragging.
    std::string tooltip{};                 ///< Optional hover tooltip text.
    bool enabled{true};                    ///< Initial enabled state.
    bool visible{true};                    ///< Initial visibility state.
};

/**
 * @struct DropdownDesc
 * @brief Configuration for a scrollable dropdown selector widget.
 */
struct DropdownDesc {
    std::string label{};                    ///< Selector caption shown above the box.
    std::vector<std::string> options{};     ///< Owned option label strings.
    size_t selectedIndex{0};                ///< Initial zero-based selection index.
    size_t* bind{nullptr};                  ///< Optional external index synced bidirectionally.
    std::function<void(size_t)> onChange{}; ///< Callback invoked when an option is selected.
    std::string tooltip{};                  ///< Optional hover tooltip text.
    bool enabled{true};                     ///< Initial enabled state.
    bool visible{true};                     ///< Initial visibility state.
};

/**
 * @struct ColorPickerDesc
 * @brief Configuration for an RGB swatch opening an interactive HSV popup picker.
 */
struct ColorPickerDesc {
    std::string label{};                              ///< Swatch caption.
    glm::vec3 color{1.0f};                            ///< Initial RGB color in `[0, 1]`.
    glm::vec3* bind{nullptr};                         ///< Optional external RGB color synced bidirectionally.
    std::function<void(const glm::vec3&)> onChange{}; ///< Callback invoked when color changes.
    std::string tooltip{};                            ///< Optional hover tooltip text.
    bool enabled{true};                               ///< Initial enabled state.
    bool visible{true};                               ///< Initial visibility state.
};

/**
 * @enum ProgressTextMode
 * @brief Readout text mode rendered inside or beside a `ProgressBar` widget.
 */
enum class ProgressTextMode : uint8_t {
    None = 0,    ///< No readout text.
    Percent = 1, ///< Percentage readout (e.g., `"75%"`).
    Ratio = 2,   ///< Normalized ratio readout (e.g., `"0.75"`).
    Custom = 3,  ///< Displays `statusText` inside/above the bar.
};

/**
 * @enum LoadingMode
 * @brief Presentation mode for the persistent multi-stage loading screen.
 */
enum class LoadingMode : uint8_t {
    FullscreenModal = 0, ///< Fullscreen dimmed modal blocking background input.
    FloatingBanner = 1,  ///< Non-blocking floating card near bottom center.
};

/**
 * @struct ProgressDesc
 * @brief Configuration for a determinate or indeterminate progress bar.
 */
struct ProgressDesc {
    float fraction{0.0f};     ///< Normalized progress `[0, 1]`, or `< 0` for indeterminate shimmer.
    std::string statusText{}; ///< Optional status/custom readout text.
    std::string label{};      ///< Optional caption rendered above/left of the track.
    ProgressTextMode textMode{ProgressTextMode::Percent}; ///< Value readout formatting mode.
    float height{18.0f};                                  ///< Track height in logical pixels.
    bool showStripes{false};                              ///< Draws subtle animated diagonal stripes along the fill.
    bool smoothAnimation{true};                           ///< Smoothly interpolates visual fill toward `fraction`.
    glm::vec4 fillColor{0.0f}; ///< Fill tint override (`alpha <= 0` uses active theme accent).
    WidgetStyle style{};       ///< Optional sparse style overrides.
    bool visible{true};        ///< Initial visibility state.
};

/**
 * @struct LoadingScreenDesc
 * @brief Configuration for a multi-stage persistent loading screen or floating progress banner.
 */
struct LoadingScreenDesc {
    LoadingMode mode{LoadingMode::FullscreenModal}; ///< Modal fullscreen or non-blocking floating banner.
    std::string title{};                            ///< Primary loading headline.
    std::string stageText{};                        ///< Current pipeline stage caption.
    std::string detailText{};                       ///< Secondary detail/file status text.
    float fraction{-1.0f};                          ///< Normalized progress `[0, 1]`, or `< 0` for indeterminate.
    bool showEta{false};                            ///< Displays elapsed/estimated time remaining when determinate.
    bool cancelable{false};                         ///< Shows a Cancel button and enables `Esc` cancellation.
    std::function<void()> onCancel{};               ///< Callback invoked when the user cancels loading.
    bool autoFadeOnComplete{false};                 ///< Automatically fades out once `fraction >= 1.0f`.
};

/**
 * @struct MessageBoxDesc
 * @brief Configuration for a queued modal message box with optional collapsible details and checkbox.
 */
struct MessageBoxDesc {
    std::string id{};                    ///< Optional deduplication identifier.
    std::string title{};                 ///< Dialog headline.
    std::string message{};               ///< Primary body message.
    std::string details{};               ///< Optional collapsible technical details text.
    MessageType type{MessageType::Info}; ///< Severity icon and accent styling.
    std::vector<std::string> buttons{};  ///< Button labels (defaults to `{"OK"}` or `{"Cancel", "OK"}`).
    int defaultButtonIndex{0};           ///< Button index activated on `Enter`.
    int cancelButtonIndex{-1};           ///< Button index activated on `Esc` (`-1` dismisses without callback).
    std::string dontAskAgainLabel{};     ///< Optional checkbox caption (e.g., `"Don't ask again"`).
    bool* dontAskAgainBind{nullptr};     ///< Optional external boolean synced with the checkbox.
    std::function<void(int)> onResult{}; ///< Callback invoked with clicked button index.
    bool dimBackground{true};            ///< Dims viewport behind the modal card.
    float maxWidth{480.0f};              ///< Maximum card width in logical pixels.
};

/**
 * @struct DialogDesc
 * @brief Configuration for a persistent retained custom dialog hosting arbitrary child widgets.
 */
struct DialogDesc {
    std::string title{};             ///< Dialog title bar caption.
    bool modal{true};                ///< Blocks background input and traps Tab focus when true.
    bool closeable{true};            ///< Shows close button (`×`) and allows `Esc` dismissal.
    bool draggable{true};            ///< Enables dragging via the dialog title bar.
    float width{420.0f};             ///< Dialog width in logical pixels.
    float maxHeight{0.0f};           ///< Optional maximum height (`<= 0` auto-fits content).
    std::function<void()> onClose{}; ///< Callback invoked when closed by user or `CloseDialog()`.
    WidgetStyle style{};             ///< Optional sparse style overrides.
};

/**
 * @struct ToastDesc
 * @brief Configuration for a non-blocking timed toast notification.
 */
struct ToastDesc {
    std::string message{};               ///< Notification text.
    MessageType type{MessageType::Info}; ///< Severity icon and accent bar.
    float durationSec{3.0f};             ///< Display duration before auto-dismissing.
    bool dismissible{true};              ///< Allows clicking the toast to dismiss early.
};

/**
 * @struct SparklineDesc
 * @brief Configuration for a real-time sparkline mini-chart with hover crosshair.
 */
struct SparklineDesc {
    std::string label{};                            ///< Chart title.
    std::vector<float> values{};                    ///< Historical sample series.
    float minValue{0.0f};                           ///< Explicit lower y-axis bound (`min == max` auto-scales).
    float maxValue{0.0f};                           ///< Explicit upper y-axis bound.
    float height{40.0f};                            ///< Chart height in pixels.
    glm::vec4 lineColor{0.24f, 0.78f, 0.96f, 1.0f}; ///< Polyline RGBA tint.
    bool visible{true};                             ///< Initial visibility state.
};

/**
 * @struct TabsDesc
 * @brief Configuration for a tabbed container widget (`AddTabs` + `AddTab`).
 */
struct TabsDesc {
    size_t activeTab{0};                    ///< Initial active tab index.
    size_t* bind{nullptr};                  ///< Optional external index synced bidirectionally.
    std::function<void(size_t)> onChange{}; ///< Callback invoked when active tab changes.
    bool visible{true};                     ///< Initial visibility state.
};

/**
 * @struct TextInputDesc
 * @brief Configuration for a single-line UTF-8 text input or search box widget.
 */
struct TextInputDesc {
    std::string label{};                              ///< Optional caption above the input box.
    std::string placeholder{};                        ///< Muted placeholder shown when empty.
    std::string value{};                              ///< Initial text value (ignored when `bind != nullptr`).
    std::string* bind{nullptr};                       ///< Optional external string synced bidirectionally.
    std::function<void(std::string_view)> onChange{}; ///< Callback invoked on text edit.
    std::function<void(std::string_view)> onSubmit{}; ///< Callback invoked on `Enter`.
    bool searchBox{false};                            ///< Shows search icon and clear (`×`) button.
    size_t maxLength{256};                            ///< Maximum UTF-8 byte length.
    bool enabled{true};                               ///< Initial enabled state.
    bool visible{true};                               ///< Initial visibility state.
};

/**
 * @struct BadgeDesc
 * @brief Configuration for a floating pill badge at arbitrary viewport coordinates.
 */
struct BadgeDesc {
    float x{0.0f};                                    ///< Viewport X position in logical pixels.
    float y{0.0f};                                    ///< Viewport Y position in logical pixels.
    std::string text{};                               ///< Caption rendered inside the badge.
    glm::vec4 accentColor{0.24f, 0.62f, 0.96f, 1.0f}; ///< Border and pill marker color.
    bool visible{true};                               ///< Initial visibility state.
};

/**
 * @struct LoadingBannerDesc
 * @brief Configuration for a centered floating frosted-glass loading banner.
 */
struct LoadingBannerDesc {
    std::string title{};      ///< Banner headline text.
    float fraction{-1.0f};    ///< Normalized progress `[0, 1]`, or `< 0` for indeterminate shimmer.
    std::string detailText{}; ///< Subtitle/detail line.
    bool isError{false};      ///< Applies error accent color when true.
    float alpha{1.0f};        ///< Opacity multiplier `[0, 1]`.
    bool visible{true};       ///< Initial visibility state.
};

/**
 * @struct Vec3EditDesc
 * @brief Configuration for a 3-component vector editor with color-coded X/Y/Z drag inputs.
 */
struct Vec3EditDesc {
    std::string label{};                              ///< Descriptive caption.
    glm::vec3 value{0.0f};                            ///< Initial vector value (ignored when `bind != nullptr`).
    float step{0.05f};                                ///< Drag scrub increment per pixel.
    glm::vec3* bind{nullptr};                         ///< Optional external `glm::vec3` synced bidirectionally.
    std::function<void(const glm::vec3&)> onChange{}; ///< Callback invoked when any component changes.
    std::string tooltip{};                            ///< Optional hover tooltip text.
    bool enabled{true};                               ///< Initial enabled state.
    bool visible{true};                               ///< Initial visibility state.
};

/**
 * @struct TreeNodeDesc
 * @brief Configuration for a collapsible, selectable hierarchy tree node.
 */
struct TreeNodeDesc {
    std::string label{};                  ///< Node caption.
    bool expanded{false};                 ///< Initial expanded state showing child widgets.
    bool selected{false};                 ///< Highlights node row as selected when true.
    std::function<void(bool)> onToggle{}; ///< Callback invoked when expand chevron is toggled.
    std::function<void()> onSelect{};     ///< Callback invoked when the node row is clicked.
    std::string tooltip{};                ///< Optional hover tooltip text.
    bool enabled{true};                   ///< Initial enabled state.
    bool visible{true};                   ///< Initial visibility state.
};

/**
 * @struct MenuItemDesc
 * @brief Entry descriptor for a floating right-click context menu.
 */
struct MenuItemDesc {
    std::string label{};             ///< Menu item caption.
    std::function<void()> onClick{}; ///< Callback invoked when clicked.
    bool separator{false};           ///< Renders a horizontal divider instead of a clickable item.
    bool enabled{true};              ///< Enables/disables item interaction.
};

/**
 * @class Widget
 * @brief Lightweight copyable generational handle referencing a persistent retained UI widget.
 * @note Safe to store, copy, or mutate across frames; becomes invalid (`IsValid() == false`) after `Remove()` or
 *       `Engine` shutdown.
 */
class Widget {
public:
    Widget() = default;

    /** @brief Returns true if the referenced widget and owning Engine are still alive. */
    [[nodiscard]] bool IsValid() const noexcept;
    /** @brief Explicit boolean conversion equivalent to `IsValid()`. */
    [[nodiscard]] explicit operator bool() const noexcept { return IsValid(); }
    /** @brief Equality comparison across handle identity and owning context. */
    [[nodiscard]] bool operator==(const Widget& other) const noexcept;

    /** @brief Removes this widget and all of its descendants from the UI tree. */
    void Remove();
    /** @brief Removes all child widgets while keeping this container alive. */
    void ClearChildren();

    /** @brief Shows or hides the widget and triggers layout update if visibility changed. */
    void SetVisible(bool visible);
    /** @brief Returns whether the widget is currently marked visible. */
    [[nodiscard]] bool IsVisible() const noexcept;
    /** @brief Enables or disables user interaction and dims visuals when disabled. */
    void SetEnabled(bool enabled);
    /** @brief Returns whether the widget is enabled. */
    [[nodiscard]] bool IsEnabled() const noexcept;
    /** @brief Updates the primary label/title text (no-op if unchanged). */
    void SetText(std::string_view text);
    /** @brief Updates the subtitle description on Toggle or LoadingBanner widgets. */
    void SetDescription(std::string_view description);
    /** @brief Updates the tint color on Label, Progress, Sparkline, or Badge widgets. */
    void SetColor(const glm::vec4& color);
    /** @brief Updates explicit viewport position on Window, standalone Panel, or Badge widgets. */
    void SetPosition(float x, float y);
    /** @brief Updates explicit dimensions on Window, Panel, Container, or ScrollArea widgets. */
    void SetSize(float width, float height = 0.0f);
    /** @brief Sets or clears the hover tooltip message for this widget. */
    void SetTooltip(std::string_view text);
    /** @brief Assigns a previously loaded font slot name (or `"default"`) to this widget subtree. */
    void SetFont(std::string_view slotName);
    /** @brief Enables or disables hover highlight animations on this widget. */
    void SetHoverEnabled(bool enabled);
    /** @brief Returns true if this widget is currently hovered by the cursor. */
    [[nodiscard]] bool IsHovered() const noexcept;
    /** @brief Applies a sparse style patch, overriding only fields set in `patch`. */
    void SetStyle(const WidgetStyle& patch);
    /** @brief Clears all per-widget style overrides back to active theme defaults. */
    void ResetStyle();
    /** @brief Updates min, max, and optional step on Slider widgets. */
    void SetRange(float min, float max, float step = 0.0f);
    /** @brief Updates the value format string on Slider widgets. */
    void SetFormat(std::string_view format);
    /** @brief Replaces the click callback on Button widgets. */
    void SetOnClick(std::function<void()> onClick);
    /** @brief Sets normalized scroll offset `[0, 1]` on ScrollArea widgets. */
    void SetScrollRatio(float ratio);
    /** @brief Scrolls a ScrollArea widget to the top. */
    void ScrollToTop();
    /** @brief Scrolls a ScrollArea widget to the bottom. */
    void ScrollToBottom();
    /** @brief Updates column count on Container widgets. */
    void SetColumns(uint32_t columns);
    /** @brief Updates child spacing on Container widgets. */
    void SetSpacing(float spacing);
    /** @brief Updates open/collapsed state on Panel, Section, or Group widgets. */
    void SetOpen(bool open);
    /** @brief Enables or disables collapsibility on Panel or Group widgets. */
    void SetCollapsible(bool collapsible);
    /** @brief Assigns a lookup tag for `FindByTag()`. */
    void SetTag(std::string_view tag);
    /** @brief Searches this widget subtree for a descendant with the given tag. */
    [[nodiscard]] Widget FindByTag(std::string_view tag) const;
    /** @brief Moves keyboard focus to this widget and reveals the focus ring. */
    void Focus();
    /** @brief Returns true if this widget currently holds keyboard focus. */
    [[nodiscard]] bool IsFocused() const noexcept;
    /** @brief Registers a per-frame synchronization callback invoked before layout. */
    void SetSyncCallback(std::function<void()> callback);

    /** @brief Updates the boolean state on Checkbox, Toggle, Option, Section, or Panel widgets. */
    void SetBool(bool value);
    /** @brief Returns the boolean state on Checkbox, Toggle, Option, Section, or Panel widgets. */
    [[nodiscard]] bool GetBool() const noexcept;
    /** @brief Updates the scalar value on Slider or Progress widgets. */
    void SetFloat(float value);
    /** @brief Returns the scalar value on Slider or Progress widgets. */
    [[nodiscard]] float GetFloat() const noexcept;
    /** @brief Updates the selected option index on Dropdown or OptionGroup widgets. */
    void SetSelectedIndex(size_t index);
    /** @brief Returns the selected option index on Dropdown or OptionGroup widgets. */
    [[nodiscard]] size_t GetSelectedIndex() const noexcept;
    /** @brief Updates the RGB color on ColorPicker widgets. */
    void SetColor3(const glm::vec3& rgb);
    /** @brief Returns the RGB color on ColorPicker widgets. */
    [[nodiscard]] glm::vec3 GetColor3() const noexcept;
    /** @brief Replaces the option list on Dropdown or OptionGroup widgets. */
    void SetOptions(std::span<const std::string_view> options);
    /** @brief Replaces the option list from null-terminated C-strings. */
    void SetOptions(std::span<const char* const> options);
    /** @brief Updates the sample series on Sparkline widgets. */
    void SetValues(std::span<const float> values);
    /** @brief Updates fraction and status text on Progress or LoadingBanner widgets. */
    void SetProgress(float fraction, std::string_view statusText = {});

    // Child widget builders
    Widget AddPanel(const PanelDesc& desc);
    Widget AddSection(std::string_view label, bool defaultOpen = true);
    Widget AddContainer(const ContainerDesc& desc = {});
    Widget AddGroup(std::string_view label = {}, bool border = true);
    Widget AddGroup(const GroupDesc& desc);
    Widget AddScrollArea(float maxHeight);
    Widget AddLabel(std::string_view text, const glm::vec4& color = glm::vec4{0.93f, 0.95f, 0.98f, 1.0f});
    Widget AddLabel(const LabelDesc& desc);
    Widget AddSeparator();
    Widget AddButton(const ButtonDesc& desc);
    Widget AddButton(std::string_view label, std::function<void()> onClick = {});
    Widget AddCheckbox(const CheckboxDesc& desc);
    Widget AddCheckbox(std::string_view label, bool& bind);
    Widget AddToggle(const ToggleDesc& desc);
    Widget AddToggle(std::string_view label, bool& bind, std::string_view description = {});
    Widget AddOption(const OptionDesc& desc);
    Widget AddOptionGroup(const OptionGroupDesc& desc);
    Widget AddSlider(const SliderDesc& desc);
    Widget AddDropdown(const DropdownDesc& desc);
    Widget AddColorPicker(const ColorPickerDesc& desc);
    Widget AddProgress(const ProgressDesc& desc = {});
    Widget AddSparkline(const SparklineDesc& desc);
    Widget AddTabs(const TabsDesc& desc = {});
    Widget AddTab(std::string_view label);
    Widget AddTextInput(const TextInputDesc& desc);
    Widget AddSearchBox(std::string_view placeholder, std::string& bind,
                        std::function<void(std::string_view)> onChange = {});

    /** @brief Updates the 3D vector value on Vec3Edit widgets. */
    void SetVec3(const glm::vec3& value);
    /** @brief Returns the 3D vector value on Vec3Edit widgets. */
    [[nodiscard]] glm::vec3 GetVec3() const noexcept;
    /** @brief Updates the selected highlight state on TreeNode or Option widgets. */
    void SetSelected(bool selected);
    /** @brief Returns whether a TreeNode or Option widget is selected. */
    [[nodiscard]] bool IsSelected() const noexcept;
    /** @brief Expands or collapses a TreeNode widget. */
    void SetExpanded(bool expanded);
    /** @brief Returns whether a TreeNode widget is expanded. */
    [[nodiscard]] bool IsExpanded() const noexcept;

    /** @brief Appends a 3-axis vector editor widget to this container. */
    Widget AddVec3Edit(const Vec3EditDesc& desc);
    /** @brief Appends a collapsible, selectable hierarchy tree node to this container. */
    Widget AddTreeNode(const TreeNodeDesc& desc);

private:
    friend struct detail::GuiAccess;
    Widget(std::weak_ptr<detail::GuiAnchor> anchor, uint64_t id) noexcept : anchor_{std::move(anchor)}, id_{id} {}

    std::weak_ptr<detail::GuiAnchor> anchor_{};
    uint64_t id_{0};
};

// --- Top-Level Factories & Theme ---

/** @brief Creates a persistent top-level glassmorphic window. */
Widget CreateWindow(const WindowDesc& desc);
/** @brief Convenience overload creating a window from title, optional coordinates, and width. */
Widget CreateWindow(std::string_view title, float x = -1.0f, float y = 16.0f, float width = 310.0f);
/** @brief Creates a persistent standalone frosted-glass panel card. */
Widget CreatePanel(const PanelDesc& desc);
/** @brief Creates a persistent floating pill badge at arbitrary viewport coordinates. */
Widget CreateBadge(const BadgeDesc& desc);
/** @brief Creates a persistent centered floating frosted-glass loading banner. */
Widget CreateLoadingBanner(const LoadingBannerDesc& desc = {});
/** @brief Removes all persistent widgets created in the active Engine UI context. */
void Clear();

/** @brief Globally enables or disables smooth hover highlights across all UI elements. */
void SetHoverEffects(bool enabled);
/** @brief Returns whether global UI hover effects are currently enabled. */
[[nodiscard]] bool AreHoverEffectsEnabled();
/** @brief Returns true if the UI is currently capturing mouse input (hovered widget, drag, popup, or modal). */
[[nodiscard]] bool WantsMouse();
/** @brief Returns true if a UI widget or modal currently captures keyboard input. */
[[nodiscard]] bool WantsKeyboard();
/** @brief Updates the active theme accent RGB color applied to sliders, checkboxes, progress bars, and highlights. */
void SetAccentColor(const glm::vec3& rgb);

// --- Modals & Fullscreen Loading Screens ---

/** @brief Displays a queued informational/warning/error dialog dismissed automatically on OK. */
void ShowMessage(std::string_view title, std::string_view message, MessageType type = MessageType::Info);
/** @brief Displays a queued OK/Cancel confirmation modal invoking `onConfirm(true)` on confirmation. */
void ShowConfirm(std::string_view title, std::string_view message, std::function<void(bool)> onConfirm);
/** @brief Displays a custom queued modal dialog configured via `MessageBoxDesc`. */
void ShowMessageBox(const MessageBoxDesc& desc);
/** @brief Displays a custom queued modal dialog with arbitrary button labels and callback index. */
void ShowMessageBox(std::string_view id, std::string_view title, std::string_view message,
                    MessageType type = MessageType::Info, std::span<const std::string_view> buttons = {},
                    std::function<void(int)> onResult = {}, bool dimBackground = true);
/** @brief Programmatically dismisses a queued modal message box (`id` empty closes the active top modal). */
void CloseMessageBox(std::string_view id = {});

/** @brief Creates a persistent retained custom dialog supporting child widgets and modal focus trapping. */
Widget CreateDialog(const DialogDesc& desc);
/** @brief Closes and removes a dialog widget created via `CreateDialog()`. */
void CloseDialog(Widget& dialog);
/** @brief Displays a modal text-input prompt dialog invoking `onSubmit(text)` on OK. */
void ShowPrompt(std::string_view title, std::string_view message, std::string_view placeholder,
                std::string_view initialText, std::function<void(std::string_view)> onSubmit);

/** @brief Queues a timed non-blocking toast notification (max 4 visible). */
void ShowToast(const ToastDesc& desc);
/** @brief Convenience overload queuing a toast notification from message, severity, and duration. */
void ShowToast(std::string_view message, MessageType type = MessageType::Info, float durationSec = 3.0f);

/** @brief Opens a floating context menu at `(x, y)` viewport coordinates. */
void ShowContextMenu(float x, float y, std::span<const MenuItemDesc> items);
/** @brief Closes any currently open context menu. */
void CloseContextMenu();

/** @brief Activates or updates a persistent multi-stage loading screen or floating banner. */
void ShowLoadingScreen(const LoadingScreenDesc& desc);
/** @brief Activates or updates a persistent fullscreen loading screen drawn automatically until hidden. */
void ShowLoadingScreen(std::string_view title, float fraction = -1.0f, std::string_view statusText = {},
                       bool isError = false);
/** @brief Updates progress fraction, stage caption, and detail text on the active loading screen. */
void UpdateLoadingProgress(float fraction, std::string_view stageText = {}, std::string_view detailText = {});
/** @brief Transitions the active loading screen into an error state with an optional Retry callback. */
void FailLoadingScreen(std::string_view errorTitle, std::string_view errorDetail = {},
                       std::function<void()> onRetry = {});
/** @brief Hides the persistent loading screen (`immediate = false` fades out smoothly). */
void HideLoadingScreen(bool immediate = false);

// --- Cross-Platform Font Discovery & Multi-Font Loading ---

/** @brief Discovers installed system and project asset TrueType/OpenType fonts across Windows, Linux, macOS, and WASM.
 */
[[nodiscard]] std::vector<FontInfo> DiscoverFonts();
/** @brief Loads or replaces a named UI font slot by file path, family name, or generic role (`"sans"`, `"mono"`,
 * `"serif"`). */
bool LoadFont(std::string_view slotName, std::string_view nameOrPath, float pixelSize = 24.0f);
/** @brief Loads a font slot along with optional bold and italic subslots for rich-text rendering. */
bool LoadFontFamily(std::string_view slotName, std::string_view familyOrPath, float pixelSize = 24.0f);
/** @brief Replaces the default UI font used by windows and widgets without an explicit `SetFont()`. */
bool SetDefaultFont(std::string_view nameOrPath, float pixelSize = 24.0f);

} // namespace bgl::gui

#endif // BGL_PUBLIC_GUI_HPP
