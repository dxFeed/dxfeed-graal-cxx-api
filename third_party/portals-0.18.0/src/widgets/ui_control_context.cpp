// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#include <portals/detail/control_context.hpp>
#include <portals/shortcut.hpp>
#include <portals/style.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <new>
#include <stdexcept>
#include <type_traits>

namespace portals::ui {
namespace {
using Code = ControlContextErrorCode;
using Kind = ControlPropertyKind;
using Mask = detail::ControlPropertyPresence;
constexpr std::size_t FRAME_CUSTOM_GLYPH_MAX_BYTES = 64;
constexpr std::size_t FRAME_FIRST_CUSTOM_GLYPH_PROPERTY = 174;
constexpr std::size_t PAINT_LIMIT_PROPERTY = 39;
constexpr std::size_t WHEEL_STEP_PROPERTY = 44;
constexpr std::size_t SLIDER_STEP_PROPERTY = 261;
constexpr std::size_t SLIDER_PAGE_STEPS_PROPERTY = 262;
constexpr std::size_t RADIO_SELECTION_MODE_PROPERTY = 263;
constexpr std::size_t FIRST_DOCUMENT_PROPERTY = 264;
constexpr std::size_t FIRST_SLIDER_APPEARANCE_PROPERTY = 281;
constexpr std::size_t MASK_PROPERTY = 285;
constexpr std::size_t MINIMUM_THUMB_PROPERTY = 47;
constexpr std::size_t ROW_HEIGHT_PROPERTY = 69;
constexpr std::size_t STATUS_ROWS_PROPERTY = 81;
constexpr std::size_t DIALOG_WIDTH_PROPERTY = 94;
constexpr std::size_t DIALOG_HEIGHT_PROPERTY = 95;
constexpr std::size_t NOTIFICATION_WIDTH_PROPERTY = 118;
constexpr std::size_t SELECTOR_SHORTCUT_PROPERTY = 142;
constexpr std::array<std::string_view, 6> FRAME_PATTERN_NAMES{"SINGLE", "PLAIN", "ROUNDED", "DOUBLE", "HEAVY", "ASCII"};
constexpr std::array<std::string_view, 5> SCROLLBAR_PATTERN_NAMES{"LEGACY", "FRAME", "MINIMAL", "ASCII",
                                                                  "FRACTIONAL_BLOCK"};
constexpr std::array<std::string_view, 4> SCROLLBAR_THUMB_PATTERN_NAMES{"LEGACY", "BLOCK", "ASCII", "FRACTIONAL_BLOCK"};
constexpr std::array<std::string_view, 3> SCROLLBAR_ARROW_PATTERN_NAMES{"LEGACY", "TRIANGLE", "ASCII"};
constexpr std::array<std::string_view, 6> TITLE_DECORATION_NAMES{"NONE",  "SPACED", "SQUARE",
                                                                 "ANGLE", "ROUND",  "PROFILE"};
constexpr std::array<std::string_view, 7> GLYPH_PROFILE_NAMES{
  "DEFAULT", "UNICODE_GLYPHS", "ASCII", "NF_ROUNDED", "NF_CHEVRON", "NF_SLASH", "NF_BACKSLASH"};
constexpr std::array<std::string_view, 2> GLYPH_FALLBACK_NAMES{"UNICODE_GLYPHS", "ASCII"};
constexpr std::array<std::string_view, 3> FRAME_TITLE_ALIGNMENT_NAMES{"START", "CENTER", "END"};
constexpr std::array<std::string_view, 3> STATE_NAMES{"UNCHECKED", "CHECKED", "MIXED"};
constexpr std::array<std::string_view, 2> CYCLE_NAMES{"TWO_STATE", "THREE_STATE"};
constexpr std::array<std::string_view, 2> RADIO_SELECTION_NAMES{"ON_ACTIVATION", "IMMEDIATE"};
constexpr std::array<std::string_view, 3> MODE_NAMES{"IMMEDIATE", "ON_COMPLETION", "EXPLICIT"};
constexpr std::array<std::string_view, 2> CHANGE_NAMES{"RECORD", "RESET_BASELINE"};
constexpr std::array<std::string_view, 3> DISPLAY_NAMES{"NORMAL", "PASSWORD", "NO_ECHO"};
constexpr std::array<std::string_view, 2> SECRET_STORAGE_NAMES{"NATIVE_GUARDED", "WIPE_ONLY"};
constexpr std::array<std::string_view, 2> PASTE_NAMES{"DISABLED", "ENABLED"};
constexpr std::array<std::string_view, 2> FLOW_NAMES{"ROW_MAJOR", "COLUMN_MAJOR"};
constexpr std::array<std::string_view, 4> ALIGN_NAMES{"START", "CENTER", "END", "STRETCH"};
constexpr std::array<std::string_view, 1> OVERFLOW_NAMES{"CLIP"};
constexpr std::array<std::string_view, 2> CHROME_NAMES{"BRACKETS", "NONE"};
constexpr std::array<std::string_view, 2> GLYPH_NAMES{"UNICODE", "ASCII"};
constexpr std::array<std::string_view, 3> BAR_POLICY_NAMES{"NEVER", "AUTO", "ALWAYS"};
constexpr std::array<std::string_view, 3> PLACEMENT_NAMES{"RESERVED", "OVERLAY", "ON_FRAME"};
constexpr std::array<std::string_view, 2> CONTENT_POLICY_NAMES{"KEEP_BODY", "REPLACE"};
constexpr std::array<std::string_view, 4> TOAST_PLACEMENT_NAMES{"BOTTOM_END", "TOP_END", "BOTTOM_START", "TOP_START"};
constexpr std::array<std::string_view, 2> TOAST_OVERFLOW_NAMES{"DROP_OLDEST_PENDING", "REJECT_NEW"};
constexpr std::array<std::string_view, 7> MESSAGE_CHOICE_NAMES{"ACKNOWLEDGE", "CONFIRM", "SAVE", "DISCARD",
                                                               "CANCEL",      "YES",     "NO"};
constexpr std::array<std::string_view, 6> DIALOG_BUTTON_NAMES{
  "OK", "OK_CANCEL", "YES_NO", "YES_NO_CANCEL", "CONFIRM_CANCEL", "SAVE_DISCARD_CANCEL"};
constexpr std::array<std::string_view, 2> CLOSE_PLACEMENT_NAMES{"START", "END"};
constexpr std::array<std::string_view, 2> DIALOG_TITLE_PLACEMENT_NAMES{"HEADING", "FRAME"};
constexpr std::array<std::string_view, 2> DIALOG_MODE_NAMES{"MODAL", "NON_MODAL"};
constexpr std::array<std::string_view, 3> DIALOG_PLACEMENT_NAMES{"CENTER", "BELOW_START", "ABOVE_START"};
constexpr std::array<std::string_view, 4> CHART_MODE_NAMES{"LINE", "CANDLES", "BARS", "OHLC"};
constexpr std::array<std::string_view, 3> CHART_GLYPH_NAMES{"ASCII", "BOX_DRAWING", "BLOCKS"};
constexpr std::array<std::string_view, 2> DOCUMENT_MODE_NAMES{"text", "hex"};
constexpr std::array<std::string_view, 3> DOCUMENT_SYNTAX_NAMES{"auto", "preview", "exact"};
constexpr std::array<std::string_view, 3> DOCUMENT_MODIFIER_NAMES{"SHIFT", "ALT", "CTRL"};
constexpr std::array<std::string_view, 8> DOCUMENT_ENCODING_NAMES{
  "UNRESOLVED", "UTF8", "UTF16LE", "UTF16BE", "UTF32LE", "UTF32BE", "WINDOWS1251", "WINDOWS1252"};
constexpr std::array<std::string_view, 2> AXIS_NAMES{"HORIZONTAL", "VERTICAL"};
constexpr std::array<std::string_view, 2> SPINNER_DIRECTION_NAMES{"FORWARD", "REVERSE"};
constexpr std::array<std::string_view, 3> SPINNER_ALIGN_NAMES{"START", "CENTER", "END"};
constexpr std::array<std::string_view, 2> SEARCH_STRATEGY_NAMES{"PREFIX", "FUZZY_PREFIX"};
constexpr std::array<std::string_view, 1> PLACEHOLDER_ALIASES{"placeHolder"};
constexpr std::array<ControlPropertyDescriptor, detail::CONTROL_PROPERTY_COUNT> PROPERTIES{
  {{"text", Kind::TEXT, 1, {}},
   {"width", Kind::SIGNED_INTEGER, 1, {}},
   {"height", Kind::SIGNED_INTEGER, 1, {}},
   {"flex", Kind::UNSIGNED_INTEGER, 1, {}},
   {"gap", Kind::SIGNED_INTEGER, 1, {}},
   {"state", Kind::ENUMERATION, 1, STATE_NAMES},
   {"cycle", Kind::ENUMERATION, 1, CYCLE_NAMES},
   {"editMode", Kind::ENUMERATION, 1, MODE_NAMES},
   {"readOnly", Kind::BOOLEAN, 1, {}},
   {"programmaticChange", Kind::ENUMERATION, 1, CHANGE_NAMES},
   {"displayMode", Kind::ENUMERATION, 1, DISPLAY_NAMES},
   {"placeholder", Kind::TEXT, 1, {}, PLACEHOLDER_ALIASES},
   {"history.enabled", Kind::BOOLEAN, 2, {}},
   {"history.maxOperations", Kind::UNSIGNED_INTEGER, 2, {}},
   {"history.maxBytes", Kind::UNSIGNED_INTEGER, 2, {}},
   {"history.groupTyping", Kind::BOOLEAN, 2, {}},
   {"history.groupDeletion", Kind::BOOLEAN, 2, {}},
   {"columns", Kind::UNSIGNED_INTEGER, 1, {}},
   {"rows", Kind::UNSIGNED_INTEGER, 1, {}},
   {"flow", Kind::ENUMERATION, 1, FLOW_NAMES},
   {"columnGap", Kind::SIGNED_INTEGER, 1, {}},
   {"rowGap", Kind::SIGNED_INTEGER, 1, {}},
   {"padding.left", Kind::SIGNED_INTEGER, 2, {}},
   {"padding.top", Kind::SIGNED_INTEGER, 2, {}},
   {"padding.right", Kind::SIGNED_INTEGER, 2, {}},
   {"padding.bottom", Kind::SIGNED_INTEGER, 2, {}},
   {"maxTracksPerAxis", Kind::UNSIGNED_INTEGER, 1, {}},
   {"maxPlacements", Kind::UNSIGNED_INTEGER, 1, {}},
   {"maxPlacementWork", Kind::UNSIGNED_INTEGER, 1, {}},
   {"scroll", Kind::BOOLEAN, 1, {}},
   {"mainAlign", Kind::ENUMERATION, 1, ALIGN_NAMES},
   {"crossAlign", Kind::ENUMERATION, 1, ALIGN_NAMES},
   {"overflow", Kind::ENUMERATION, 1, OVERFLOW_NAMES},
   {"limits.maxInputBytes", Kind::UNSIGNED_INTEGER, 2, {}},
   {"limits.maxClusterBytes", Kind::UNSIGNED_INTEGER, 2, {}},
   {"limits.maxGraphemes", Kind::UNSIGNED_INTEGER, 2, {}},
   {"limits.maxCells", Kind::UNSIGNED_INTEGER, 2, {}},
   {"chrome", Kind::ENUMERATION, 1, CHROME_NAMES},
   {"glyphs", Kind::ENUMERATION, 1, GLYPH_NAMES},
   {"maxPaintCells", Kind::UNSIGNED_INTEGER, 1, {}},
   {"value", Kind::FLOATING_POINT, 1, {}},
   {"minimum", Kind::FLOATING_POINT, 1, {}},
   {"maximum", Kind::FLOATING_POINT, 1, {}},
   {"preferredWidth", Kind::SIGNED_INTEGER, 1, {}},
   {"wheelStep", Kind::FLOATING_POINT, 1, {}},
   {"keyStep", Kind::UNSIGNED_INTEGER, 1, {}},
   {"pageOverlap", Kind::UNSIGNED_INTEGER, 1, {}},
   {"minimumThumb", Kind::SIGNED_INTEGER, 1, {}},
   {"focusable", Kind::BOOLEAN, 1, {}},
   {"horizontal", Kind::ENUMERATION, 1, BAR_POLICY_NAMES},
   {"vertical", Kind::ENUMERATION, 1, BAR_POLICY_NAMES},
   {"placement", Kind::ENUMERATION, 1, PLACEMENT_NAMES},
   {"axis", Kind::ENUMERATION, 1, AXIS_NAMES},
   {"frame.enabled", Kind::BOOLEAN, 2, {}},
   {"frame.glyphs", Kind::ENUMERATION, 2, GLYPH_NAMES},
   {"frame.maxPaintCells", Kind::UNSIGNED_INTEGER, 2, {}},
   {"horizontalAlign", Kind::ENUMERATION, 1, ALIGN_NAMES},
   {"verticalAlign", Kind::ENUMERATION, 1, ALIGN_NAMES},
   {"initiallyOpen", Kind::BOOLEAN, 1, {}},
   {"format.maxBytesPerBinding", Kind::UNSIGNED_INTEGER, 2, {}},
   {"format.strokeSeparator", Kind::LITERAL_STRING, 2, {}},
   {"format.alternativeSeparator", Kind::LITERAL_STRING, 2, {}},
   {"format.repeatMarker", Kind::LITERAL_STRING, 2, {}},
   {"format.releaseMarker", Kind::LITERAL_STRING, 2, {}},
   {"format.unknownMarker", Kind::LITERAL_STRING, 2, {}},
   {"emptyText", Kind::LITERAL_STRING, 1, {}},
   {"unavailableText", Kind::LITERAL_STRING, 1, {}},
   {"entrySeparator", Kind::LITERAL_STRING, 1, {}},
   {"overflowMarker", Kind::LITERAL_STRING, 1, {}},
   {"rowHeight", Kind::SIGNED_INTEGER, 1, {}},
   {"overscanRows", Kind::UNSIGNED_INTEGER, 1, {}},
   {"maxColumns", Kind::UNSIGNED_INTEGER, 1, {}},
   {"maxPreparedCells", Kind::UNSIGNED_INTEGER, 1, {}},
   {"maxPreparedTextBytes", Kind::UNSIGNED_INTEGER, 1, {}},
   {"mode", Kind::ENUMERATION, 1, CHART_MODE_NAMES},
   {"chartGlyphSet", Kind::ENUMERATION, 1, CHART_GLYPH_NAMES},
   {"candleGap", Kind::SIGNED_INTEGER, 1, {}},
   {"yRange.enabled", Kind::BOOLEAN, 2, {}},
   {"yRange.minimum", Kind::FLOATING_POINT, 2, {}},
   {"yRange.maximum", Kind::FLOATING_POINT, 2, {}},
   {"showStatus", Kind::BOOLEAN, 1, {}},
   {"statusRows", Kind::SIGNED_INTEGER, 1, {}},
   {"contentPolicy", Kind::ENUMERATION, 1, CONTENT_POLICY_NAMES},
   {"spinnerInterval", Kind::UNSIGNED_INTEGER, 1, {}},
   {"labels.loading", Kind::TEXT, 2, {}},
   {"labels.empty", Kind::TEXT, 2, {}},
   {"labels.error", Kind::TEXT, 2, {}},
   {"labels.offline", Kind::TEXT, 2, {}},
   {"labels.refreshing", Kind::TEXT, 2, {}},
   {"labels.retry", Kind::TEXT, 2, {}},
   {"maxLayers", Kind::UNSIGNED_INTEGER, 1, {}},
   {"title", Kind::TEXT, 1, {}},
   {"dialog.mode", Kind::ENUMERATION, 2, DIALOG_MODE_NAMES},
   {"dialog.placement", Kind::ENUMERATION, 2, DIALOG_PLACEMENT_NAMES},
   {"dialog.maximumPanelSize.width", Kind::SIGNED_INTEGER, 3, {}},
   {"dialog.maximumPanelSize.height", Kind::SIGNED_INTEGER, 3, {}},
   {"dialog.viewportMargin", Kind::SIGNED_INTEGER, 2, {}},
   {"dialog.anchorGap", Kind::SIGNED_INTEGER, 2, {}},
   {"dialog.closeOnEscape", Kind::BOOLEAN, 2, {}},
   {"dialog.frame.glyphs", Kind::ENUMERATION, 3, GLYPH_NAMES},
   {"dialog.frame.maxPaintCells", Kind::UNSIGNED_INTEGER, 3, {}},
   {"body", Kind::TEXT, 1, {}},
   {"message.labels.acknowledge", Kind::TEXT, 3, {}},
   {"message.labels.confirm", Kind::TEXT, 3, {}},
   {"message.labels.save", Kind::TEXT, 3, {}},
   {"message.labels.discard", Kind::TEXT, 3, {}},
   {"message.labels.cancel", Kind::TEXT, 3, {}},
   {"message.defaultChoice.enabled", Kind::BOOLEAN, 3, {}},
   {"message.defaultChoice.value", Kind::ENUMERATION, 3, MESSAGE_CHOICE_NAMES},
   {"message.allowDestructiveDefault", Kind::BOOLEAN, 2, {}},
   {"message.textLimits.maxInputBytes", Kind::UNSIGNED_INTEGER, 3, {}},
   {"message.textLimits.maxClusterBytes", Kind::UNSIGNED_INTEGER, 3, {}},
   {"message.textLimits.maxGraphemes", Kind::UNSIGNED_INTEGER, 3, {}},
   {"message.textLimits.maxCells", Kind::UNSIGNED_INTEGER, 3, {}},
   {"message.maxBodyLines", Kind::UNSIGNED_INTEGER, 2, {}},
   {"notification.capacity", Kind::UNSIGNED_INTEGER, 2, {}},
   {"notification.maxVisible", Kind::UNSIGNED_INTEGER, 2, {}},
   {"notification.placement", Kind::ENUMERATION, 2, TOAST_PLACEMENT_NAMES},
   {"notification.maximumWidth", Kind::SIGNED_INTEGER, 2, {}},
   {"notification.margin", Kind::SIGNED_INTEGER, 2, {}},
   {"notification.gap", Kind::SIGNED_INTEGER, 2, {}},
   {"notification.overflow", Kind::ENUMERATION, 2, TOAST_OVERFLOW_NAMES},
   {"notification.refreshDeduplicated", Kind::BOOLEAN, 2, {}},
   {"notification.reducedMotion", Kind::BOOLEAN, 2, {}},
   {"notification.textLimits.maxInputBytes", Kind::UNSIGNED_INTEGER, 3, {}},
   {"notification.textLimits.maxClusterBytes", Kind::UNSIGNED_INTEGER, 3, {}},
   {"notification.textLimits.maxGraphemes", Kind::UNSIGNED_INTEGER, 3, {}},
   {"notification.textLimits.maxCells", Kind::UNSIGNED_INTEGER, 3, {}},
   {"notification.actionLabelBytes", Kind::UNSIGNED_INTEGER, 2, {}},
   {"notification.dedupKeyBytes", Kind::UNSIGNED_INTEGER, 2, {}},
   {"notification.maxPaintCells", Kind::UNSIGNED_INTEGER, 2, {}},
   {"themeSelector.labels.apply", Kind::TEXT, 3, {}},
   {"themeSelector.labels.cancel", Kind::TEXT, 3, {}},
   {"themeSelector.labels.closeKeepingPreview", Kind::TEXT, 3, {}},
   {"themeSelector.labels.emptyStatus", Kind::TEXT, 3, {}},
   {"themeSelector.labels.errorStatus", Kind::TEXT, 3, {}},
   {"themeSelector.labels.conflictStatus", Kind::TEXT, 3, {}},
   {"themeSelector.textLimits.maxInputBytes", Kind::UNSIGNED_INTEGER, 3, {}},
   {"themeSelector.textLimits.maxClusterBytes", Kind::UNSIGNED_INTEGER, 3, {}},
   {"themeSelector.textLimits.maxGraphemes", Kind::UNSIGNED_INTEGER, 3, {}},
   {"themeSelector.textLimits.maxCells", Kind::UNSIGNED_INTEGER, 3, {}},
   {"themeSelector.openingShortcut.enabled", Kind::BOOLEAN, 3, {}},
   {"themeSelector.openingShortcut.value", Kind::LITERAL_STRING, 3, {}},
   {"themeCatalog.maxChoices", Kind::UNSIGNED_INTEGER, 2, {}},
   {"themeCatalog.maxIdBytes", Kind::UNSIGNED_INTEGER, 2, {}},
   {"themeCatalog.maxLabelBytes", Kind::UNSIGNED_INTEGER, 2, {}},
   {"themeCatalog.maxDescriptionBytes", Kind::UNSIGNED_INTEGER, 2, {}},
   {"themeCatalog.maxTextBytes", Kind::UNSIGNED_INTEGER, 2, {}},
   {"themeCatalog.textLimits.maxInputBytes", Kind::UNSIGNED_INTEGER, 3, {}},
   {"themeCatalog.textLimits.maxClusterBytes", Kind::UNSIGNED_INTEGER, 3, {}},
   {"themeCatalog.textLimits.maxGraphemes", Kind::UNSIGNED_INTEGER, 3, {}},
   {"themeCatalog.textLimits.maxCells", Kind::UNSIGNED_INTEGER, 3, {}},
   {"themeCatalog.initialId.enabled", Kind::BOOLEAN, 3, {}},
   {"themeCatalog.initialId.value", Kind::LITERAL_STRING, 3, {}},
   {"themeCatalog.layers.enabled", Kind::BOOLEAN, 3, {}},
   {"themeCatalog.layers.maxLayers", Kind::UNSIGNED_INTEGER, 3, {}},
   {"themeCatalog.layers.maxRules", Kind::UNSIGNED_INTEGER, 3, {}},
   {"themeCatalog.layers.maxDeclarations", Kind::UNSIGNED_INTEGER, 3, {}},
   {"themeCatalog.layers.maxOwnedBytes", Kind::UNSIGNED_INTEGER, 3, {}},
   {"securePolicy.maxBytes", Kind::UNSIGNED_INTEGER, 2, {}},
   {"securePolicy.storage", Kind::ENUMERATION, 2, SECRET_STORAGE_NAMES},
   {"securePolicy.lockPages", Kind::BOOLEAN, 2, {}},
   {"securePolicy.excludeFromDumps", Kind::BOOLEAN, 2, {}},
   {"securePolicy.encryptWhileIdle", Kind::BOOLEAN, 2, {}},
   {"pastePolicy", Kind::ENUMERATION, 1, PASTE_NAMES},
   {"frame.pattern", Kind::ENUMERATION, 2, FRAME_PATTERN_NAMES},
   {"frame.sides.top", Kind::BOOLEAN, 3, {}},
   {"frame.sides.right", Kind::BOOLEAN, 3, {}},
   {"frame.sides.bottom", Kind::BOOLEAN, 3, {}},
   {"frame.sides.left", Kind::BOOLEAN, 3, {}},
   {"frame.title", Kind::TEXT, 2, {}},
   {"frame.titleAlignment", Kind::ENUMERATION, 2, FRAME_TITLE_ALIGNMENT_NAMES},
   {"frame.maxTitleBytes", Kind::UNSIGNED_INTEGER, 2, {}},
   {"frame.customGlyphs.enabled", Kind::BOOLEAN, 3, {}},
   {"frame.customGlyphs.topLeft", Kind::LITERAL_STRING, 3, {}},
   {"frame.customGlyphs.topRight", Kind::LITERAL_STRING, 3, {}},
   {"frame.customGlyphs.bottomLeft", Kind::LITERAL_STRING, 3, {}},
   {"frame.customGlyphs.bottomRight", Kind::LITERAL_STRING, 3, {}},
   {"frame.customGlyphs.horizontal", Kind::LITERAL_STRING, 3, {}},
   {"frame.customGlyphs.vertical", Kind::LITERAL_STRING, 3, {}},
   {"dialog.closeButton.enabled", Kind::BOOLEAN, 3, {}},
   {"dialog.closeButton.placement", Kind::ENUMERATION, 3, CLOSE_PLACEMENT_NAMES},
   {"dialog.closeButton.focusable", Kind::BOOLEAN, 3, {}},
   {"message.labels.yes", Kind::TEXT, 3, {}},
   {"message.labels.no", Kind::TEXT, 3, {}},
   {"message.buttons", Kind::ENUMERATION, 2, DIALOG_BUTTON_NAMES},
   {"message.order.first", Kind::ENUMERATION, 3, MESSAGE_CHOICE_NAMES},
   {"message.order.second", Kind::ENUMERATION, 3, MESSAGE_CHOICE_NAMES},
   {"message.order.third", Kind::ENUMERATION, 3, MESSAGE_CHOICE_NAMES},
   {"frame.titleDecoration", Kind::ENUMERATION, 2, TITLE_DECORATION_NAMES},
   {"frame.customTitleDecoration.enabled", Kind::BOOLEAN, 3, {}},
   {"frame.customTitleDecoration.prefix", Kind::LITERAL_STRING, 3, {}},
   {"frame.customTitleDecoration.suffix", Kind::LITERAL_STRING, 3, {}},
   {"preset", Kind::ENUMERATION, 1, SPINNER_PRESET_NAMES},
   {"frames", Kind::LITERAL_STRING, 1, {}},
   {"interval", Kind::UNSIGNED_INTEGER, 1, {}},
   {"direction", Kind::ENUMERATION, 1, SPINNER_DIRECTION_NAMES},
   {"alignment", Kind::ENUMERATION, 1, SPINNER_ALIGN_NAMES},
   {"active", Kind::BOOLEAN, 1, {}},
   {"reducedMotion", Kind::BOOLEAN, 1, {}},
   {"label", Kind::TEXT, 1, {}},
   {"maxFrames", Kind::UNSIGNED_INTEGER, 1, {}},
   {"maxFrameBytes", Kind::UNSIGNED_INTEGER, 1, {}},
   {"maxFrameCells", Kind::UNSIGNED_INTEGER, 1, {}},
   {"scrollbar.pattern", Kind::ENUMERATION, 2, SCROLLBAR_PATTERN_NAMES},
   {"scrollbar.ends", Kind::BOOLEAN, 2, {}},
   {"scrollbar.maxGlyphBytes", Kind::UNSIGNED_INTEGER, 2, {}},
   {"scrollbar.horizontal.track", Kind::LITERAL_STRING, 3, {}},
   {"scrollbar.horizontal.thumb", Kind::LITERAL_STRING, 3, {}},
   {"scrollbar.horizontal.start", Kind::LITERAL_STRING, 3, {}},
   {"scrollbar.horizontal.end", Kind::LITERAL_STRING, 3, {}},
   {"scrollbar.vertical.track", Kind::LITERAL_STRING, 3, {}},
   {"scrollbar.vertical.thumb", Kind::LITERAL_STRING, 3, {}},
   {"scrollbar.vertical.start", Kind::LITERAL_STRING, 3, {}},
   {"scrollbar.vertical.end", Kind::LITERAL_STRING, 3, {}},
   {"scrollbar.corner", Kind::LITERAL_STRING, 2, {}},
   {"help", Kind::TEXT, 1, {}},
   {"required", Kind::BOOLEAN, 1, {}},
   {"requiredMessage", Kind::TEXT, 1, {}},
   {"document", Kind::TEXT, 1, {}},
   {"maxDocumentBytes", Kind::UNSIGNED_INTEGER, 1, {}},
   {"maxMatches", Kind::UNSIGNED_INTEGER, 1, {}},
   {"previousLabel", Kind::TEXT, 1, {}},
   {"nextLabel", Kind::TEXT, 1, {}},
   {"clearLabel", Kind::TEXT, 1, {}},
   {"maxLines", Kind::UNSIGNED_INTEGER, 1, {}},
   {"maxBytes", Kind::UNSIGNED_INTEGER, 1, {}},
   {"maxBatchBytes", Kind::UNSIGNED_INTEGER, 1, {}},
   {"maxRecordBytes", Kind::UNSIGNED_INTEGER, 1, {}},
   {"followTail", Kind::BOOLEAN, 1, {}},
   {"searchStrategy", Kind::ENUMERATION, 1, SEARCH_STRATEGY_NAMES},
   {"arrows", Kind::BOOLEAN, 1, {}},
   {"arrowDelay", Kind::UNSIGNED_INTEGER, 1, {}},
   {"arrowRepeat", Kind::UNSIGNED_INTEGER, 1, {}},
   {"scrollbar.horizontal.backward", Kind::LITERAL_STRING, 3, {}},
   {"scrollbar.horizontal.forward", Kind::LITERAL_STRING, 3, {}},
   {"scrollbar.vertical.backward", Kind::LITERAL_STRING, 3, {}},
   {"scrollbar.vertical.forward", Kind::LITERAL_STRING, 3, {}},
   {"scrollbar.trackPattern", Kind::ENUMERATION, 2, SCROLLBAR_PATTERN_NAMES},
   {"scrollbar.thumbPattern", Kind::ENUMERATION, 2, SCROLLBAR_THUMB_PATTERN_NAMES},
   {"scrollbar.arrowPattern", Kind::ENUMERATION, 2, SCROLLBAR_ARROW_PATTERN_NAMES},
   {"scrollbar.horizontal.thumbStart", Kind::LITERAL_STRING, 3, {}},
   {"scrollbar.horizontal.thumbBody", Kind::LITERAL_STRING, 3, {}},
   {"scrollbar.horizontal.thumbEnd", Kind::LITERAL_STRING, 3, {}},
   {"scrollbar.horizontal.thumbSingle", Kind::LITERAL_STRING, 3, {}},
   {"scrollbar.vertical.thumbStart", Kind::LITERAL_STRING, 3, {}},
   {"scrollbar.vertical.thumbBody", Kind::LITERAL_STRING, 3, {}},
   {"scrollbar.vertical.thumbEnd", Kind::LITERAL_STRING, 3, {}},
   {"scrollbar.vertical.thumbSingle", Kind::LITERAL_STRING, 3, {}},
   {"glyphProfile", Kind::ENUMERATION, 1, GLYPH_PROFILE_NAMES},
   {"glyphFallback", Kind::ENUMERATION, 1, GLYPH_FALLBACK_NAMES},
   {"fitWidth", Kind::BOOLEAN, 1, {}},
   {"fitHeight", Kind::BOOLEAN, 1, {}},
   {"flexX", Kind::UNSIGNED_INTEGER, 1, {}},
   {"flexY", Kind::UNSIGNED_INTEGER, 1, {}},
   {"minWidth", Kind::SIGNED_INTEGER, 1, {}},
   {"maxWidth", Kind::SIGNED_INTEGER, 1, {}},
   {"minHeight", Kind::SIGNED_INTEGER, 1, {}},
   {"maxHeight", Kind::SIGNED_INTEGER, 1, {}},
   {"radioInitial.enabled", Kind::BOOLEAN, 2, {}},
   {"radioInitial.index", Kind::UNSIGNED_INTEGER, 2, {}},
   {"step", Kind::FLOATING_POINT, 1, {}},
   {"pageSteps", Kind::UNSIGNED_INTEGER, 1, {}},
   {"radioSelectionMode", Kind::ENUMERATION, 1, RADIO_SELECTION_NAMES},
   {"file", Kind::LITERAL_STRING, 1, {}},
   {"lineNumbers", Kind::BOOLEAN, 1, {}},
   {"wrap", Kind::BOOLEAN, 1, {}},
   {"encoding", Kind::ENUMERATION, 1, DOCUMENT_ENCODING_NAMES},
   {"fastScroll", Kind::UNSIGNED_INTEGER, 1, {}},
   {"fastKeyModifier", Kind::ENUMERATION, 1, DOCUMENT_MODIFIER_NAMES},
   {"fastWheelModifier", Kind::ENUMERATION, 1, DOCUMENT_MODIFIER_NAMES},
   {"mode", Kind::ENUMERATION, 1, DOCUMENT_MODE_NAMES},
   {"hex.bytesPerRow", Kind::UNSIGNED_INTEGER, 2, {}},
   {"hex.groupSize", Kind::UNSIGNED_INTEGER, 2, {}},
   {"hex.uppercase", Kind::BOOLEAN, 2, {}},
   {"hex.showAscii", Kind::BOOLEAN, 2, {}},
   {"hex.autoFit", Kind::BOOLEAN, 2, {}},
   {"language", Kind::LITERAL_STRING, 1, {}},
   {"syntax", Kind::ENUMERATION, 1, DOCUMENT_SYNTAX_NAMES},
   {"maxAutoHighlightBytes", Kind::UNSIGNED_INTEGER, 1, {}},
   {"tailWorkTurns", Kind::UNSIGNED_INTEGER, 1, {}},
   {"skin", Kind::LITERAL_STRING, 1, {}},
   {"glyphs.track", Kind::LITERAL_STRING, 2, {}},
   {"glyphs.fill", Kind::LITERAL_STRING, 2, {}},
   {"glyphs.thumb", Kind::LITERAL_STRING, 2, {}},
   {"mask", Kind::LITERAL_STRING, 1, {}},
   {"dialog.titlePlacement", Kind::ENUMERATION, 2, DIALOG_TITLE_PLACEMENT_NAMES},
   {"dialog.frame.pattern", Kind::ENUMERATION, 3, FRAME_PATTERN_NAMES},
   {"dialog.frame.titleDecoration", Kind::ENUMERATION, 3, TITLE_DECORATION_NAMES},
   {"dialog.frame.titleAlignment", Kind::ENUMERATION, 3, FRAME_TITLE_ALIGNMENT_NAMES},
   {"dialog.frame.maxTitleBytes", Kind::UNSIGNED_INTEGER, 3, {}}}};
static_assert(std::ranges::all_of(PROPERTIES, [](const auto &property) {
  return !property.path.empty();
}));

template <class... Indices> constexpr Mask propertyMask(Indices... indices) {
  Mask mask;

  (mask.set(indices), ...);

  return mask;
}

constexpr Mask FRAME_MASK = propertyMask(53, 54, 55, 165, 166, 167, 168, 169, 170, 171, 172, 173, 174, 175, 176, 177,
                                         178, 179, 189, 190, 191, 192);
constexpr Mask PROFILE_MASK = propertyMask(249, 250);
constexpr Mask SIZING_MASK = propertyMask(251, 252, 253, 254, 255, 256, 257, 258);
constexpr Mask SIZE_MASK = propertyMask(1, 2, 3) | SIZING_MASK | FRAME_MASK | PROFILE_MASK;
constexpr Mask TEXT_MASK = propertyMask(0);
constexpr Mask PASSWORD_MASK =
  SIZE_MASK | TEXT_MASK | propertyMask(7, 8, 10, 11, 33, 34, 35, 36, 159, 160, 161, 162, 163, 164);
constexpr Mask BUTTON_MASK = SIZE_MASK | TEXT_MASK | propertyMask(37);
constexpr Mask BORDER_MASK = SIZE_MASK | propertyMask(38, 39);
constexpr Mask GAUGE_MASK = BORDER_MASK | propertyMask(40, 41, 42, 43);
constexpr Mask SLIDER_MASK =
  SIZE_MASK | propertyMask(8, 39, 40, 41, 42, 43, SLIDER_STEP_PROPERTY, SLIDER_PAGE_STEPS_PROPERTY, 281, 282, 283, 284);
constexpr Mask SPINNER_MASK = SIZE_MASK | propertyMask(39, 193, 194, 195, 196, 197, 198, 199, 200, 201, 202, 203);
constexpr Mask SCROLLBAR_MASK = propertyMask(204, 205, 206, 207, 208, 209, 210, 211, 212, 213, 214, 215, 234, 235, 236,
                                             237, 238, 239, 240, 241, 242, 243, 244, 245, 246, 247, 248);
constexpr Mask SCROLL_COMMON_MASK =
  SIZE_MASK | SCROLLBAR_MASK | propertyMask(8, 38, 39, 44, 45, 46, 47, 48, 231, 232, 233);
constexpr Mask SCROLL_AREA_MASK = SCROLL_COMMON_MASK | propertyMask(49, 50, 51, 53, 54, 55);
constexpr Mask DOCUMENT_VIEW_MASK =
  SCROLL_AREA_MASK | propertyMask(264, 265, 266, 267, 268, 269, 270, 271, 272, 273, 274, 275, 276, 277, 278, 279, 280);
constexpr Mask SCROLL_BAR_MASK = SCROLL_COMMON_MASK | propertyMask(52);
constexpr Mask LOG_VIEW_MASK = SIZE_MASK | TEXT_MASK | propertyMask(8, 225, 226, 227, 228, 229);
constexpr Mask OVERLAY_MASK = SIZE_MASK | propertyMask(22, 23, 24, 25, 56, 57);
constexpr Mask KEY_HELP_COMMON_MASK = SIZE_MASK | propertyMask(59, 60, 61, 62, 63, 64, 65, 66);
constexpr Mask HELP_VIEW_MASK = KEY_HELP_COMMON_MASK | propertyMask(58);
constexpr Mask KEY_HINTS_MASK = KEY_HELP_COMMON_MASK | propertyMask(67, 68);
constexpr Mask VIRTUAL_LIST_MASK = SIZE_MASK | propertyMask(69, 70);
constexpr Mask VIRTUAL_TABLE_MASK = VIRTUAL_LIST_MASK | propertyMask(71, 72, 73);
constexpr Mask CHART_MASK = SIZE_MASK | propertyMask(74, 75, 76, 77, 78, 79);
constexpr Mask DATA_STATE_MASK = SIZE_MASK | propertyMask(80, 81, 82, 83, 84, 85, 86, 87, 88, 89);
constexpr Mask OVERLAY_HOST_MASK = SIZE_MASK | propertyMask(90);
constexpr Mask DIALOG_MASK =
  propertyMask(91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 180, 181, 182, 286, 287, 288, 289, 290);
constexpr Mask MESSAGE_MASK = DIALOG_MASK | propertyMask(101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112,
                                                         113, 114, 183, 184, 185, 186, 187, 188);
constexpr Mask NOTIFICATION_MASK =
  OVERLAY_MASK | propertyMask(115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130);
constexpr Mask THEME_SELECTOR_MASK =
  DIALOG_MASK | propertyMask(131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142);
constexpr Mask THEME_CATALOG_MASK =
  THEME_SELECTOR_MASK | propertyMask(143, 144, 145, 146, 147, 148, 149, 150, 151, 152, 153, 154, 155, 156, 157, 158);
constexpr Mask POSITIVE_UNSIGNED_MASK = propertyMask(
  3, 17, 18, 26, 27, 28, PAINT_LIMIT_PROPERTY, 45, 55, 59, 71, 72, 73, 83, 90, 100, 110, 111, 112, 113, 114, 115, 116,
  124, 125, 126, 127, 128, 129, 130, 137, 138, 139, 140, 143, 144, 145, 146, 147, 148, 149, 150, 151, 155, 156, 157,
  158, 172, 195, 201, 202, 203, 206, 221, 225, 226, 227, 228, 232, 233, 253, 254, SLIDER_PAGE_STEPS_PROPERTY, 290);
constexpr Mask RADIO_MASK = SIZE_MASK | propertyMask(8, 259, 260, RADIO_SELECTION_MODE_PROPERTY);
constexpr Mask CHECK_MASK = SIZE_MASK | TEXT_MASK | propertyMask(5, 6);
constexpr Mask SWITCH_MASK = CHECK_MASK | propertyMask(8);
constexpr Mask LAYOUT_MASK = SIZE_MASK | propertyMask(4, 22, 23, 24, 25, 30, 31, 32);
constexpr Mask EDIT_MASK = SIZE_MASK | TEXT_MASK | propertyMask(7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 33, 34, 35, 36);
constexpr Mask SPIN_BOX_MASK =
  EDIT_MASK | propertyMask(40, 41, 42, SLIDER_STEP_PROPERTY, SLIDER_PAGE_STEPS_PROPERTY, 281);
constexpr Mask MASKED_INPUT_MASK = EDIT_MASK | propertyMask(MASK_PROPERTY);
constexpr Mask TEXT_AREA_MASK = SIZE_MASK | TEXT_MASK | propertyMask(8, 12, 13, 14, 15, 16, 33, 34, 35, 36);
constexpr Mask CHOICE_MASK = EDIT_MASK | propertyMask(230);
constexpr Mask FORM_FIELD_MASK = EDIT_MASK | LAYOUT_MASK | propertyMask(200, 216, 217, 218);
constexpr Mask FIND_BAR_MASK = EDIT_MASK | LAYOUT_MASK | propertyMask(219, 220, 221, 222, 223, 224);
constexpr Mask ALL_MASK = [] {
  Mask mask;

  for (std::size_t index = 0; index < PROPERTIES.size(); ++index) {
    mask.set(index);
  }

  return mask;
}();
constexpr Mask GRID_MASK = SIZE_MASK | propertyMask(17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29);
constexpr std::size_t BUILTIN_COUNT = 8;
constexpr auto FRAME_SCHEMA =
  std::to_array({PROPERTIES[53],  PROPERTIES[54],  PROPERTIES[55],  PROPERTIES[165], PROPERTIES[166], PROPERTIES[167],
                 PROPERTIES[168], PROPERTIES[169], PROPERTIES[170], PROPERTIES[171], PROPERTIES[172], PROPERTIES[173],
                 PROPERTIES[174], PROPERTIES[175], PROPERTIES[176], PROPERTIES[177], PROPERTIES[178], PROPERTIES[179],
                 PROPERTIES[189], PROPERTIES[190], PROPERTIES[191], PROPERTIES[192], PROPERTIES[249], PROPERTIES[250]});
constexpr auto SIZING_SCHEMA = std::to_array({PROPERTIES[251], PROPERTIES[252], PROPERTIES[253], PROPERTIES[254],
                                              PROPERTIES[255], PROPERTIES[256], PROPERTIES[257], PROPERTIES[258]});

template <std::size_t N> constexpr auto withFrame(const std::array<ControlPropertyDescriptor, N> &base) {
  std::array<ControlPropertyDescriptor, N + FRAME_SCHEMA.size() + SIZING_SCHEMA.size()> result{};
  std::ranges::copy(base, result.begin());
  std::ranges::copy(FRAME_SCHEMA, result.begin() + N);
  std::ranges::copy(SIZING_SCHEMA, result.begin() + N + FRAME_SCHEMA.size());

  return result;
}

constexpr auto SIZE_SCHEMA =
  withFrame(std::to_array({PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[4], PROPERTIES[22], PROPERTIES[23],
                           PROPERTIES[24], PROPERTIES[25], PROPERTIES[30], PROPERTIES[31], PROPERTIES[32]}));
constexpr auto TEXT_SCHEMA = withFrame(std::to_array({PROPERTIES[0], PROPERTIES[1], PROPERTIES[2], PROPERTIES[3]}));
constexpr auto BUTTON_SCHEMA =
  withFrame(std::to_array({PROPERTIES[0], PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[37]}));
constexpr auto BORDER_SCHEMA =
  withFrame(std::to_array({PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[38], PROPERTIES[39]}));
constexpr auto GAUGE_SCHEMA =
  withFrame(std::to_array({PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[38], PROPERTIES[39], PROPERTIES[40],
                           PROPERTIES[41], PROPERTIES[42], PROPERTIES[43]}));
constexpr auto SLIDER_SCHEMA = withFrame(std::to_array(
  {PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[8], PROPERTIES[39], PROPERTIES[40], PROPERTIES[41],
   PROPERTIES[42], PROPERTIES[43], PROPERTIES[SLIDER_STEP_PROPERTY], PROPERTIES[SLIDER_PAGE_STEPS_PROPERTY],
   PROPERTIES[281], PROPERTIES[282], PROPERTIES[283], PROPERTIES[284]}));
constexpr auto SPINNER_SCHEMA =
  withFrame(std::to_array({PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[39], PROPERTIES[193],
                           PROPERTIES[194], PROPERTIES[195], PROPERTIES[196], PROPERTIES[197], PROPERTIES[198],
                           PROPERTIES[199], PROPERTIES[200], PROPERTIES[201], PROPERTIES[202], PROPERTIES[203]}));
constexpr auto RADIO_SCHEMA =
  withFrame(std::to_array({PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[8], PROPERTIES[259], PROPERTIES[260],
                           PROPERTIES[RADIO_SELECTION_MODE_PROPERTY]}));
constexpr auto CHECK_SCHEMA =
  withFrame(std::to_array({PROPERTIES[0], PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[5], PROPERTIES[6]}));
constexpr auto SWITCH_SCHEMA = withFrame(std::to_array(
  {PROPERTIES[0], PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[5], PROPERTIES[6], PROPERTIES[8]}));
constexpr auto SCROLL_AREA_SCHEMA = withFrame(
  std::to_array({PROPERTIES[1],   PROPERTIES[2],   PROPERTIES[3],   PROPERTIES[8],   PROPERTIES[38],  PROPERTIES[39],
                 PROPERTIES[44],  PROPERTIES[45],  PROPERTIES[46],  PROPERTIES[47],  PROPERTIES[48],  PROPERTIES[49],
                 PROPERTIES[50],  PROPERTIES[51],  PROPERTIES[204], PROPERTIES[205], PROPERTIES[206], PROPERTIES[207],
                 PROPERTIES[208], PROPERTIES[209], PROPERTIES[210], PROPERTIES[211], PROPERTIES[212], PROPERTIES[213],
                 PROPERTIES[214], PROPERTIES[215], PROPERTIES[231], PROPERTIES[232], PROPERTIES[233], PROPERTIES[234],
                 PROPERTIES[235], PROPERTIES[236], PROPERTIES[237], PROPERTIES[238], PROPERTIES[239], PROPERTIES[240],
                 PROPERTIES[241], PROPERTIES[242], PROPERTIES[243], PROPERTIES[244], PROPERTIES[245], PROPERTIES[246],
                 PROPERTIES[247], PROPERTIES[248]}));
constexpr auto DOCUMENT_VIEW_SCHEMA = [] {
  constexpr auto DOCUMENT_PROPERTIES = FIRST_SLIDER_APPEARANCE_PROPERTY - FIRST_DOCUMENT_PROPERTY;
  std::array<ControlPropertyDescriptor, SCROLL_AREA_SCHEMA.size() + DOCUMENT_PROPERTIES> schema{};
  std::ranges::copy(SCROLL_AREA_SCHEMA, schema.begin());
  for (std::size_t index = 0; index < DOCUMENT_PROPERTIES; ++index) {
    schema[SCROLL_AREA_SCHEMA.size() + index] = PROPERTIES[FIRST_DOCUMENT_PROPERTY + index];
  }
  return schema;
}();
constexpr auto SCROLL_BAR_SCHEMA = withFrame(std::to_array(
  {PROPERTIES[1],   PROPERTIES[2],   PROPERTIES[3],   PROPERTIES[8],   PROPERTIES[38],  PROPERTIES[39],
   PROPERTIES[44],  PROPERTIES[45],  PROPERTIES[46],  PROPERTIES[47],  PROPERTIES[48],  PROPERTIES[52],
   PROPERTIES[204], PROPERTIES[205], PROPERTIES[206], PROPERTIES[207], PROPERTIES[208], PROPERTIES[209],
   PROPERTIES[210], PROPERTIES[211], PROPERTIES[212], PROPERTIES[213], PROPERTIES[214], PROPERTIES[215],
   PROPERTIES[231], PROPERTIES[232], PROPERTIES[233], PROPERTIES[234], PROPERTIES[235], PROPERTIES[236],
   PROPERTIES[237], PROPERTIES[238], PROPERTIES[239], PROPERTIES[240], PROPERTIES[241], PROPERTIES[242],
   PROPERTIES[243], PROPERTIES[244], PROPERTIES[245], PROPERTIES[246], PROPERTIES[247], PROPERTIES[248]}));
constexpr auto LOG_VIEW_SCHEMA =
  withFrame(std::to_array({PROPERTIES[0], PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[8], PROPERTIES[225],
                           PROPERTIES[226], PROPERTIES[227], PROPERTIES[228], PROPERTIES[229]}));
constexpr auto OVERLAY_SCHEMA =
  withFrame(std::to_array({PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[22], PROPERTIES[23], PROPERTIES[24],
                           PROPERTIES[25], PROPERTIES[56], PROPERTIES[57]}));
constexpr auto HELP_VIEW_SCHEMA = withFrame(
  std::to_array({PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[58], PROPERTIES[59], PROPERTIES[60],
                 PROPERTIES[61], PROPERTIES[62], PROPERTIES[63], PROPERTIES[64], PROPERTIES[65], PROPERTIES[66]}));
constexpr auto KEY_HINTS_SCHEMA = withFrame(std::to_array(
  {PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[59], PROPERTIES[60], PROPERTIES[61], PROPERTIES[62],
   PROPERTIES[63], PROPERTIES[64], PROPERTIES[65], PROPERTIES[66], PROPERTIES[67], PROPERTIES[68]}));
constexpr auto VIRTUAL_LIST_SCHEMA =
  withFrame(std::to_array({PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[69], PROPERTIES[70]}));
constexpr auto VIRTUAL_TABLE_SCHEMA =
  withFrame(std::to_array({PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[69], PROPERTIES[70], PROPERTIES[71],
                           PROPERTIES[72], PROPERTIES[73]}));
constexpr auto CHART_SCHEMA =
  withFrame(std::to_array({PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[74], PROPERTIES[75], PROPERTIES[76],
                           PROPERTIES[77], PROPERTIES[78], PROPERTIES[79]}));
constexpr auto DATA_STATE_SCHEMA = withFrame(std::to_array(
  {PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[80], PROPERTIES[81], PROPERTIES[82], PROPERTIES[83],
   PROPERTIES[84], PROPERTIES[85], PROPERTIES[86], PROPERTIES[87], PROPERTIES[88], PROPERTIES[89]}));
constexpr auto OVERLAY_HOST_SCHEMA =
  withFrame(std::to_array({PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[90]}));
constexpr auto DIALOG_SCHEMA =
  std::to_array({PROPERTIES[91], PROPERTIES[92], PROPERTIES[93], PROPERTIES[94], PROPERTIES[95], PROPERTIES[96],
                 PROPERTIES[97], PROPERTIES[98], PROPERTIES[99], PROPERTIES[100], PROPERTIES[180], PROPERTIES[181],
                 PROPERTIES[182], PROPERTIES[286], PROPERTIES[287], PROPERTIES[288], PROPERTIES[289], PROPERTIES[290]});
constexpr auto MESSAGE_SCHEMA =
  std::to_array({PROPERTIES[91],  PROPERTIES[92],  PROPERTIES[93],  PROPERTIES[94],  PROPERTIES[95],  PROPERTIES[96],
                 PROPERTIES[97],  PROPERTIES[98],  PROPERTIES[99],  PROPERTIES[100], PROPERTIES[101], PROPERTIES[102],
                 PROPERTIES[103], PROPERTIES[104], PROPERTIES[105], PROPERTIES[106], PROPERTIES[107], PROPERTIES[108],
                 PROPERTIES[109], PROPERTIES[110], PROPERTIES[111], PROPERTIES[112], PROPERTIES[113], PROPERTIES[114],
                 PROPERTIES[180], PROPERTIES[181], PROPERTIES[182], PROPERTIES[183], PROPERTIES[184], PROPERTIES[185],
                 PROPERTIES[186], PROPERTIES[187], PROPERTIES[188], PROPERTIES[286], PROPERTIES[287], PROPERTIES[288],
                 PROPERTIES[289], PROPERTIES[290]});
constexpr auto NOTIFICATION_SCHEMA =
  withFrame(std::to_array({PROPERTIES[1],   PROPERTIES[2],   PROPERTIES[3],   PROPERTIES[22],  PROPERTIES[23],
                           PROPERTIES[24],  PROPERTIES[25],  PROPERTIES[56],  PROPERTIES[57],  PROPERTIES[115],
                           PROPERTIES[116], PROPERTIES[117], PROPERTIES[118], PROPERTIES[119], PROPERTIES[120],
                           PROPERTIES[121], PROPERTIES[122], PROPERTIES[123], PROPERTIES[124], PROPERTIES[125],
                           PROPERTIES[126], PROPERTIES[127], PROPERTIES[128], PROPERTIES[129], PROPERTIES[130]}));
constexpr auto THEME_SELECTOR_SCHEMA =
  std::to_array({PROPERTIES[91],  PROPERTIES[92],  PROPERTIES[93],  PROPERTIES[94],  PROPERTIES[95],  PROPERTIES[96],
                 PROPERTIES[97],  PROPERTIES[98],  PROPERTIES[99],  PROPERTIES[100], PROPERTIES[131], PROPERTIES[132],
                 PROPERTIES[133], PROPERTIES[134], PROPERTIES[135], PROPERTIES[136], PROPERTIES[137], PROPERTIES[138],
                 PROPERTIES[139], PROPERTIES[140], PROPERTIES[141], PROPERTIES[142], PROPERTIES[180], PROPERTIES[181],
                 PROPERTIES[182], PROPERTIES[286], PROPERTIES[287], PROPERTIES[288], PROPERTIES[289], PROPERTIES[290]});
constexpr auto THEME_CATALOG_SCHEMA =
  std::to_array({PROPERTIES[91],  PROPERTIES[92],  PROPERTIES[93],  PROPERTIES[94],  PROPERTIES[95],  PROPERTIES[96],
                 PROPERTIES[97],  PROPERTIES[98],  PROPERTIES[99],  PROPERTIES[100], PROPERTIES[131], PROPERTIES[132],
                 PROPERTIES[133], PROPERTIES[134], PROPERTIES[135], PROPERTIES[136], PROPERTIES[137], PROPERTIES[138],
                 PROPERTIES[139], PROPERTIES[140], PROPERTIES[141], PROPERTIES[142], PROPERTIES[143], PROPERTIES[144],
                 PROPERTIES[145], PROPERTIES[146], PROPERTIES[147], PROPERTIES[148], PROPERTIES[149], PROPERTIES[150],
                 PROPERTIES[151], PROPERTIES[152], PROPERTIES[153], PROPERTIES[154], PROPERTIES[155], PROPERTIES[156],
                 PROPERTIES[157], PROPERTIES[158], PROPERTIES[180], PROPERTIES[181], PROPERTIES[182], PROPERTIES[286],
                 PROPERTIES[287], PROPERTIES[288], PROPERTIES[289], PROPERTIES[290]});
constexpr auto EDIT_SCHEMA = withFrame(
  std::to_array({PROPERTIES[0], PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[7], PROPERTIES[8],
                 PROPERTIES[9], PROPERTIES[10], PROPERTIES[11], PROPERTIES[12], PROPERTIES[13], PROPERTIES[14],
                 PROPERTIES[15], PROPERTIES[16], PROPERTIES[33], PROPERTIES[34], PROPERTIES[35], PROPERTIES[36]}));
constexpr auto TEXT_AREA_SCHEMA = withFrame(std::to_array(
  {PROPERTIES[0], PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[8], PROPERTIES[12], PROPERTIES[13],
   PROPERTIES[14], PROPERTIES[15], PROPERTIES[16], PROPERTIES[33], PROPERTIES[34], PROPERTIES[35], PROPERTIES[36]}));
constexpr auto SPIN_BOX_SCHEMA = [] {
  std::array<ControlPropertyDescriptor, EDIT_SCHEMA.size() + 6> schema{};
  std::ranges::copy(EDIT_SCHEMA, schema.begin());
  std::size_t index = EDIT_SCHEMA.size();
  for (const auto property :
       std::array<std::size_t, 6>{40, 41, 42, SLIDER_STEP_PROPERTY, SLIDER_PAGE_STEPS_PROPERTY, 281}) {
    schema[index++] = PROPERTIES[property];
  }
  return schema;
}();
constexpr auto MASKED_INPUT_SCHEMA = [] {
  std::array<ControlPropertyDescriptor, EDIT_SCHEMA.size() + 1> schema{};
  std::ranges::copy(EDIT_SCHEMA, schema.begin());
  schema.back() = PROPERTIES[MASK_PROPERTY];
  return schema;
}();
constexpr auto CHOICE_SCHEMA = [] {
  std::array<ControlPropertyDescriptor, EDIT_SCHEMA.size() + 1> schema{};
  std::ranges::copy(EDIT_SCHEMA, schema.begin());
  schema.back() = PROPERTIES[230];
  return schema;
}();
constexpr auto FORM_FIELD_SCHEMA = withFrame(
  std::to_array({PROPERTIES[0],  PROPERTIES[1],  PROPERTIES[2],   PROPERTIES[3],   PROPERTIES[4],   PROPERTIES[7],
                 PROPERTIES[8],  PROPERTIES[9],  PROPERTIES[10],  PROPERTIES[11],  PROPERTIES[12],  PROPERTIES[13],
                 PROPERTIES[14], PROPERTIES[15], PROPERTIES[16],  PROPERTIES[22],  PROPERTIES[23],  PROPERTIES[24],
                 PROPERTIES[25], PROPERTIES[30], PROPERTIES[31],  PROPERTIES[32],  PROPERTIES[33],  PROPERTIES[34],
                 PROPERTIES[35], PROPERTIES[36], PROPERTIES[200], PROPERTIES[216], PROPERTIES[217], PROPERTIES[218]}));
constexpr auto FIND_BAR_SCHEMA = withFrame(std::to_array(
  {PROPERTIES[0],   PROPERTIES[1],   PROPERTIES[2],   PROPERTIES[3],  PROPERTIES[4],  PROPERTIES[7],   PROPERTIES[8],
   PROPERTIES[9],   PROPERTIES[10],  PROPERTIES[11],  PROPERTIES[12], PROPERTIES[13], PROPERTIES[14],  PROPERTIES[15],
   PROPERTIES[16],  PROPERTIES[22],  PROPERTIES[23],  PROPERTIES[24], PROPERTIES[25], PROPERTIES[30],  PROPERTIES[31],
   PROPERTIES[32],  PROPERTIES[33],  PROPERTIES[34],  PROPERTIES[35], PROPERTIES[36], PROPERTIES[219], PROPERTIES[220],
   PROPERTIES[221], PROPERTIES[222], PROPERTIES[223], PROPERTIES[224]}));
constexpr auto PASSWORD_SCHEMA = withFrame(std::to_array(
  {PROPERTIES[0], PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[7], PROPERTIES[8], PROPERTIES[10],
   PROPERTIES[11], PROPERTIES[33], PROPERTIES[34], PROPERTIES[35], PROPERTIES[36], PROPERTIES[159], PROPERTIES[160],
   PROPERTIES[161], PROPERTIES[162], PROPERTIES[163], PROPERTIES[164]}));
constexpr auto GRID_SCHEMA =
  withFrame(std::to_array({PROPERTIES[1], PROPERTIES[2], PROPERTIES[3], PROPERTIES[17], PROPERTIES[18], PROPERTIES[19],
                           PROPERTIES[20], PROPERTIES[21], PROPERTIES[22], PROPERTIES[23], PROPERTIES[24],
                           PROPERTIES[25], PROPERTIES[26], PROPERTIES[27], PROPERTIES[28], PROPERTIES[29]}));

// Exported descriptors and accepted leaves must remain the same finite vocabulary.
template <std::size_t N>
constexpr bool schemaMatchesMask(const std::array<ControlPropertyDescriptor, N> &schema, Mask expected) {
  Mask actual;

  for (const auto &descriptor : schema) {
    // A public property spelling can have a type-specific enum vocabulary (Chart/DocumentView mode).
    const auto found = std::ranges::find_if(PROPERTIES, [&](const auto &candidate) {
      return candidate.path == descriptor.path && candidate.enumNames.data() == descriptor.enumNames.data();
    });

    if (found == PROPERTIES.end()) {
      return false;
    }

    const auto index = static_cast<std::size_t>(found - PROPERTIES.begin());

    if (actual.test(index)) {
      return false;
    }

    actual.set(index);
  }

  return actual == expected;
}

static_assert(schemaMatchesMask(FRAME_SCHEMA, FRAME_MASK | PROFILE_MASK));
static_assert(schemaMatchesMask(SIZE_SCHEMA, LAYOUT_MASK));
static_assert(schemaMatchesMask(TEXT_SCHEMA, TEXT_MASK | SIZE_MASK));
static_assert(schemaMatchesMask(BUTTON_SCHEMA, BUTTON_MASK));
static_assert(schemaMatchesMask(BORDER_SCHEMA, BORDER_MASK));
static_assert(schemaMatchesMask(GAUGE_SCHEMA, GAUGE_MASK));
static_assert(schemaMatchesMask(SLIDER_SCHEMA, SLIDER_MASK));
static_assert(schemaMatchesMask(SPINNER_SCHEMA, SPINNER_MASK));
static_assert(schemaMatchesMask(CHECK_SCHEMA, CHECK_MASK));
static_assert(schemaMatchesMask(SWITCH_SCHEMA, SWITCH_MASK));
static_assert(schemaMatchesMask(RADIO_SCHEMA, RADIO_MASK));
static_assert(schemaMatchesMask(SCROLL_AREA_SCHEMA, SCROLL_AREA_MASK));
static_assert(schemaMatchesMask(DOCUMENT_VIEW_SCHEMA, DOCUMENT_VIEW_MASK));
static_assert(schemaMatchesMask(SCROLL_BAR_SCHEMA, SCROLL_BAR_MASK));
static_assert(schemaMatchesMask(LOG_VIEW_SCHEMA, LOG_VIEW_MASK));
static_assert(schemaMatchesMask(OVERLAY_SCHEMA, OVERLAY_MASK));
static_assert(schemaMatchesMask(HELP_VIEW_SCHEMA, HELP_VIEW_MASK));
static_assert(schemaMatchesMask(KEY_HINTS_SCHEMA, KEY_HINTS_MASK));
static_assert(schemaMatchesMask(VIRTUAL_LIST_SCHEMA, VIRTUAL_LIST_MASK));
static_assert(schemaMatchesMask(VIRTUAL_TABLE_SCHEMA, VIRTUAL_TABLE_MASK));
static_assert(schemaMatchesMask(CHART_SCHEMA, CHART_MASK));
static_assert(schemaMatchesMask(DATA_STATE_SCHEMA, DATA_STATE_MASK));
static_assert(schemaMatchesMask(OVERLAY_HOST_SCHEMA, OVERLAY_HOST_MASK));
static_assert(schemaMatchesMask(DIALOG_SCHEMA, DIALOG_MASK));
static_assert(schemaMatchesMask(MESSAGE_SCHEMA, MESSAGE_MASK));
static_assert(schemaMatchesMask(NOTIFICATION_SCHEMA, NOTIFICATION_MASK));
static_assert(schemaMatchesMask(THEME_SELECTOR_SCHEMA, THEME_SELECTOR_MASK));
static_assert(schemaMatchesMask(THEME_CATALOG_SCHEMA, THEME_CATALOG_MASK));
static_assert(schemaMatchesMask(EDIT_SCHEMA, EDIT_MASK));
static_assert(schemaMatchesMask(SPIN_BOX_SCHEMA, SPIN_BOX_MASK));
static_assert(schemaMatchesMask(MASKED_INPUT_SCHEMA, MASKED_INPUT_MASK));
static_assert(schemaMatchesMask(TEXT_AREA_SCHEMA, TEXT_AREA_MASK));
static_assert(schemaMatchesMask(CHOICE_SCHEMA, CHOICE_MASK));
static_assert(schemaMatchesMask(FORM_FIELD_SCHEMA, FORM_FIELD_MASK));
static_assert(schemaMatchesMask(FIND_BAR_SCHEMA, FIND_BAR_MASK));
static_assert(schemaMatchesMask(PASSWORD_SCHEMA, PASSWORD_MASK));
static_assert(schemaMatchesMask(GRID_SCHEMA, GRID_MASK));

bool builtin(std::string_view name) noexcept {
  return name == "Spacer" || name == "Spacing" || name == "VBox" || name == "HBox" || name == "Label" ||
         name == "Switch" || name == "Button" || name == "CheckBox" || name == "LineEdit" || name == "ThreeState" ||
         name == "Password" || name == "FormField" || name == "FindBar" || name == "ComboBox" || name == "DropDown" ||
         name == "StatusBar" || name == "RadioGroup" || name == "Slider" || name == "SpinBox" ||
         name == "MaskedInput" || name == "TextArea";
}

Mask builtinMask(std::string_view name) noexcept {
  if (name == "Spacer" || name == "Spacing") {
    return {};
  }
  if (name == "Button") {
    return BUTTON_MASK;
  }

  if (name == "Border") {
    return BORDER_MASK;
  }

  if (name == "Gauge") {
    return GAUGE_MASK;
  }
  if (name == "SpinBox") {
    return SPIN_BOX_MASK;
  }
  if (name == "MaskedInput") {
    return MASKED_INPUT_MASK;
  }

  if (name == "TextArea") {
    return TEXT_AREA_MASK;
  }
  if (name == "Slider") {
    return SLIDER_MASK;
  }
  if (name == "VBox" || name == "HBox" || name == "StatusBar") {
    return LAYOUT_MASK;
  }

  if (name == "Switch") {
    return SWITCH_MASK;
  }

  if (name == "RadioGroup") {
    return RADIO_MASK;
  }

  if (name == "CheckBox" || name == "ThreeState") {
    return CHECK_MASK;
  }

  if (name == "FindBar") {
    return FIND_BAR_MASK;
  }

  if (name == "FormField") {
    return FORM_FIELD_MASK;
  }

  if (name == "ComboBox" || name == "DropDown") {
    return CHOICE_MASK;
  }

  if (name == "LineEdit") {
    return EDIT_MASK;
  }
  if (name == "Password") {
    return PASSWORD_MASK;
  }

  return TEXT_MASK | SIZE_MASK;
}

bool identifier(std::string_view name) noexcept {
  const auto first = [](unsigned char ch) {
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_';
  };

  if (name.empty() || !first(static_cast<unsigned char>(name.front()))) {
    return false;
  }

  return std::ranges::all_of(name.substr(1), [&](unsigned char ch) {
    return first(ch) || (ch >= '0' && ch <= '9');
  });
}

std::size_t propertyIndex(std::string_view path) noexcept {
  for (std::size_t index = 0; index < PROPERTIES.size(); ++index) {
    if (PROPERTIES[index].path == path) {
      return index;
    }
  }

  return PROPERTIES.size();
}

std::shared_ptr<const ControlSourceOrigin> sourceFor(const ControlSettings &settings, std::string_view path) noexcept {
  for (const auto &entry : settings.origins) {
    if (entry.path == path) {
      return entry.source;
    }
  }

  return settings.origin;
}

ControlContextError error(Code code, std::string_view type, std::string_view path = {},
                          std::shared_ptr<const ControlSourceOrigin> origin = {}) {
  auto detail = std::make_shared<ControlContextDiagnostic>();
  detail->path = type;

  if (!path.empty()) {
    detail->path += '.';
    detail->path += path;
  }

  detail->origin = std::move(origin);

  return {code, std::move(detail)};
}

ControlContextError exceptionError() noexcept {
  try {
    throw;
  } catch (const std::bad_alloc &) {
    return {Code::NO_MEMORY, {}};
  } catch (const std::length_error &) {
    return {Code::NO_MEMORY, {}};
  } catch (...) {
    return {Code::CONFIGURATION_FAILED, {}};
  }
}

// This finite list is the complete scalar vocabulary; there is no field reflection.
// Slices preserve both indexed context traversal and the historical recipe copy order.
#define PORTALS_CONTROL_BASE_LEAVES(X)                                                                                 \
  X(text, 0)                                                                                                           \
  X(width, 1)                                                                                                          \
  X(height, 2)                                                                                                         \
  X(flex, 3)                                                                                                           \
  X(gap, 4)                                                                                                            \
  X(state, 5)                                                                                                          \
  X(cycle, 6)                                                                                                          \
  X(editMode, 7)                                                                                                       \
  X(readOnly, 8)                                                                                                       \
  X(programmaticChange, 9)                                                                                             \
  X(displayMode, 10)

#define PORTALS_CONTROL_LAYOUT_LEAVES(X)                                                                               \
  X(placeholder, 11)                                                                                                   \
  X(history.enabled, 12)                                                                                               \
  X(history.maxOperations, 13)                                                                                         \
  X(history.maxBytes, 14)                                                                                              \
  X(history.groupTyping, 15)                                                                                           \
  X(history.groupDeletion, 16)                                                                                         \
  X(grid.columns, 17)                                                                                                  \
  X(grid.rows, 18)                                                                                                     \
  X(grid.flow, 19)                                                                                                     \
  X(grid.columnGap, 20)                                                                                                \
  X(grid.rowGap, 21)                                                                                                   \
  X(grid.paddingLeft, 22)                                                                                              \
  X(grid.paddingTop, 23)                                                                                               \
  X(grid.paddingRight, 24)                                                                                             \
  X(grid.paddingBottom, 25)                                                                                            \
  X(grid.maxTracksPerAxis, 26)                                                                                         \
  X(grid.maxPlacements, 27)                                                                                            \
  X(grid.maxPlacementWork, 28)                                                                                         \
  X(grid.scroll, 29)                                                                                                   \
  X(linear.mainAlign, 30)                                                                                              \
  X(linear.crossAlign, 31)                                                                                             \
  X(linear.overflow, 32)                                                                                               \
  X(limits.maxInputBytes, 33)                                                                                          \
  X(limits.maxClusterBytes, 34)                                                                                        \
  X(limits.maxGraphemes, 35)                                                                                           \
  X(limits.maxCells, 36)                                                                                               \
  X(chrome, 37)                                                                                                        \
  X(glyphs, 38)                                                                                                        \
  X(maxPaintCells, 39)                                                                                                 \
  X(value, 40)                                                                                                         \
  X(minimum, 41)                                                                                                       \
  X(maximum, 42)                                                                                                       \
  X(preferredWidth, 43)                                                                                                \
  X(wheelStep, 44)                                                                                                     \
  X(keyStep, 45)                                                                                                       \
  X(pageOverlap, 46)                                                                                                   \
  X(minimumThumb, 47)                                                                                                  \
  X(focusable, 48)                                                                                                     \
  X(horizontal, 49)                                                                                                    \
  X(vertical, 50)                                                                                                      \
  X(placement, 51)                                                                                                     \
  X(axis, 52)

#define PORTALS_CONTROL_FRAME_BASE_LEAVES(X)                                                                           \
  X(frame.enabled, 53)                                                                                                 \
  X(frame.glyphs, 54)                                                                                                  \
  X(frame.maxPaintCells, 55)

#define PORTALS_CONTROL_VIEW_LEAVES(X)                                                                                 \
  X(horizontalAlign, 56)                                                                                               \
  X(verticalAlign, 57)                                                                                                 \
  X(initiallyOpen, 58)                                                                                                 \
  X(format.maxBytesPerBinding, 59)                                                                                     \
  X(format.strokeSeparator, 60)                                                                                        \
  X(format.alternativeSeparator, 61)                                                                                   \
  X(format.repeatMarker, 62)                                                                                           \
  X(format.releaseMarker, 63)                                                                                          \
  X(format.unknownMarker, 64)                                                                                          \
  X(emptyText, 65)                                                                                                     \
  X(unavailableText, 66)                                                                                               \
  X(entrySeparator, 67)                                                                                                \
  X(overflowMarker, 68)                                                                                                \
  X(rowHeight, 69)                                                                                                     \
  X(overscanRows, 70)                                                                                                  \
  X(maxColumns, 71)                                                                                                    \
  X(maxPreparedCells, 72)                                                                                              \
  X(maxPreparedTextBytes, 73)                                                                                          \
  X(mode, 74)                                                                                                          \
  X(chartGlyphSet, 75)                                                                                                 \
  X(candleGap, 76)                                                                                                     \
  X(yRange.enabled, 77)                                                                                                \
  X(yRange.minimum, 78)                                                                                                \
  X(yRange.maximum, 79)                                                                                                \
  X(showStatus, 80)                                                                                                    \
  X(statusRows, 81)                                                                                                    \
  X(contentPolicy, 82)                                                                                                 \
  X(spinnerInterval, 83)

#define PORTALS_CONTROL_DIALOG_BASE_LEAVES(X)                                                                          \
  X(labels.loading, 84)                                                                                                \
  X(labels.empty, 85)                                                                                                  \
  X(labels.error, 86)                                                                                                  \
  X(labels.offline, 87)                                                                                                \
  X(labels.refreshing, 88)                                                                                             \
  X(labels.retry, 89)                                                                                                  \
  X(maxLayers, 90)                                                                                                     \
  X(title, 91)                                                                                                         \
  X(dialog.mode, 92)                                                                                                   \
  X(dialog.placement, 93)                                                                                              \
  X(dialog.maximumPanelSize.width, 94)                                                                                 \
  X(dialog.maximumPanelSize.height, 95)                                                                                \
  X(dialog.viewportMargin, 96)                                                                                         \
  X(dialog.anchorGap, 97)                                                                                              \
  X(dialog.closeOnEscape, 98)

#define PORTALS_CONTROL_COMPOSITE_LEAVES(X)                                                                            \
  X(dialog.frame.glyphs, 99)                                                                                           \
  X(dialog.frame.maxPaintCells, 100)                                                                                   \
  X(body, 101)                                                                                                         \
  X(message.labels.acknowledge, 102)                                                                                   \
  X(message.labels.confirm, 103)                                                                                       \
  X(message.labels.save, 104)                                                                                          \
  X(message.labels.discard, 105)                                                                                       \
  X(message.labels.cancel, 106)                                                                                        \
  X(message.defaultChoice.enabled, 107)                                                                                \
  X(message.defaultChoice.value, 108)                                                                                  \
  X(message.allowDestructiveDefault, 109)                                                                              \
  X(message.textLimits.maxInputBytes, 110)                                                                             \
  X(message.textLimits.maxClusterBytes, 111)                                                                           \
  X(message.textLimits.maxGraphemes, 112)                                                                              \
  X(message.textLimits.maxCells, 113)                                                                                  \
  X(message.maxBodyLines, 114)                                                                                         \
  X(notification.capacity, 115)                                                                                        \
  X(notification.maxVisible, 116)                                                                                      \
  X(notification.placement, 117)                                                                                       \
  X(notification.maximumWidth, 118)                                                                                    \
  X(notification.margin, 119)                                                                                          \
  X(notification.gap, 120)                                                                                             \
  X(notification.overflow, 121)                                                                                        \
  X(notification.refreshDeduplicated, 122)                                                                             \
  X(notification.reducedMotion, 123)                                                                                   \
  X(notification.textLimits.maxInputBytes, 124)                                                                        \
  X(notification.textLimits.maxClusterBytes, 125)                                                                      \
  X(notification.textLimits.maxGraphemes, 126)                                                                         \
  X(notification.textLimits.maxCells, 127)                                                                             \
  X(notification.actionLabelBytes, 128)                                                                                \
  X(notification.dedupKeyBytes, 129)                                                                                   \
  X(notification.maxPaintCells, 130)                                                                                   \
  X(themeSelector.labels.apply, 131)                                                                                   \
  X(themeSelector.labels.cancel, 132)                                                                                  \
  X(themeSelector.labels.closeKeepingPreview, 133)                                                                     \
  X(themeSelector.labels.emptyStatus, 134)                                                                             \
  X(themeSelector.labels.errorStatus, 135)                                                                             \
  X(themeSelector.labels.conflictStatus, 136)                                                                          \
  X(themeSelector.textLimits.maxInputBytes, 137)                                                                       \
  X(themeSelector.textLimits.maxClusterBytes, 138)                                                                     \
  X(themeSelector.textLimits.maxGraphemes, 139)                                                                        \
  X(themeSelector.textLimits.maxCells, 140)                                                                            \
  X(themeSelector.openingShortcut.enabled, 141)                                                                        \
  X(themeSelector.openingShortcut.value, 142)                                                                          \
  X(themeCatalog.maxChoices, 143)                                                                                      \
  X(themeCatalog.maxIdBytes, 144)                                                                                      \
  X(themeCatalog.maxLabelBytes, 145)                                                                                   \
  X(themeCatalog.maxDescriptionBytes, 146)                                                                             \
  X(themeCatalog.maxTextBytes, 147)                                                                                    \
  X(themeCatalog.textLimits.maxInputBytes, 148)                                                                        \
  X(themeCatalog.textLimits.maxClusterBytes, 149)                                                                      \
  X(themeCatalog.textLimits.maxGraphemes, 150)                                                                         \
  X(themeCatalog.textLimits.maxCells, 151)                                                                             \
  X(themeCatalog.initialId.enabled, 152)                                                                               \
  X(themeCatalog.initialId.value, 153)                                                                                 \
  X(themeCatalog.layers.enabled, 154)                                                                                  \
  X(themeCatalog.layers.maxLayers, 155)                                                                                \
  X(themeCatalog.layers.maxRules, 156)                                                                                 \
  X(themeCatalog.layers.maxDeclarations, 157)                                                                          \
  X(themeCatalog.layers.maxOwnedBytes, 158)

#define PORTALS_CONTROL_SECURE_EDITOR_LEAVES(X)                                                                        \
  X(securePolicy.maxBytes, 159)                                                                                        \
  X(securePolicy.storage, 160)                                                                                         \
  X(securePolicy.lockPages, 161)                                                                                       \
  X(securePolicy.excludeFromDumps, 162)                                                                                \
  X(securePolicy.encryptWhileIdle, 163)                                                                                \
  X(pastePolicy, 164)

#define PORTALS_CONTROL_FRAME_DETAIL_LEAVES(X)                                                                         \
  X(frame.pattern, 165)                                                                                                \
  X(frame.sides.top, 166)                                                                                              \
  X(frame.sides.right, 167)                                                                                            \
  X(frame.sides.bottom, 168)                                                                                           \
  X(frame.sides.left, 169)                                                                                             \
  X(frame.title, 170)                                                                                                  \
  X(frame.titleAlignment, 171)                                                                                         \
  X(frame.maxTitleBytes, 172)                                                                                          \
  X(frame.customGlyphs.enabled, 173)                                                                                   \
  X(frame.customGlyphs.topLeft, 174)                                                                                   \
  X(frame.customGlyphs.topRight, 175)                                                                                  \
  X(frame.customGlyphs.bottomLeft, 176)                                                                                \
  X(frame.customGlyphs.bottomRight, 177)                                                                               \
  X(frame.customGlyphs.horizontal, 178)                                                                                \
  X(frame.customGlyphs.vertical, 179)

#define PORTALS_CONTROL_DIALOG_ACTION_LEAVES(X)                                                                        \
  X(dialog.closeButton.enabled, 180)                                                                                   \
  X(dialog.closeButton.placement, 181)                                                                                 \
  X(dialog.closeButton.focusable, 182)                                                                                 \
  X(message.labels.yes, 183)                                                                                           \
  X(message.labels.no, 184)                                                                                            \
  X(message.buttons, 185)                                                                                              \
  X(message.order.first, 186)                                                                                          \
  X(message.order.second, 187)                                                                                         \
  X(message.order.third, 188)

#define PORTALS_CONTROL_TITLE_DECORATION_LEAVES(X)                                                                     \
  X(frame.titleDecoration, 189)                                                                                        \
  X(frame.customTitleDecoration.enabled, 190)                                                                          \
  X(frame.customTitleDecoration.prefix, 191)                                                                           \
  X(frame.customTitleDecoration.suffix, 192)

#define PORTALS_CONTROL_SPINNER_LEAVES(X)                                                                              \
  X(spinnerPreset, 193)                                                                                                \
  X(spinnerFrames, 194)                                                                                                \
  X(spinnerTick, 195)                                                                                                  \
  X(spinnerDirection, 196)                                                                                             \
  X(spinnerAlignment, 197)                                                                                             \
  X(spinnerActive, 198)                                                                                                \
  X(spinnerReducedMotion, 199)                                                                                         \
  X(spinnerLabel, 200)                                                                                                 \
  X(spinnerMaxFrames, 201)                                                                                             \
  X(spinnerMaxFrameBytes, 202)                                                                                         \
  X(spinnerMaxFrameCells, 203)

#define PORTALS_CONTROL_SCROLLBAR_LEAVES(X)                                                                            \
  X(scrollbar.pattern, 204)                                                                                            \
  X(scrollbar.ends, 205)                                                                                               \
  X(scrollbar.maxGlyphBytes, 206)                                                                                      \
  X(scrollbar.horizontal.track, 207)                                                                                   \
  X(scrollbar.horizontal.thumb, 208)                                                                                   \
  X(scrollbar.horizontal.start, 209)                                                                                   \
  X(scrollbar.horizontal.end, 210)                                                                                     \
  X(scrollbar.vertical.track, 211)                                                                                     \
  X(scrollbar.vertical.thumb, 212)                                                                                     \
  X(scrollbar.vertical.start, 213)                                                                                     \
  X(scrollbar.vertical.end, 214)                                                                                       \
  X(scrollbar.corner, 215)                                                                                             \
  X(fieldHelp, 216)                                                                                                    \
  X(fieldRequired, 217)                                                                                                \
  X(fieldRequiredMessage, 218)                                                                                         \
  X(findDocument, 219)                                                                                                 \
  X(findMaxDocumentBytes, 220)                                                                                         \
  X(findMaxMatches, 221)                                                                                               \
  X(findPreviousLabel, 222)                                                                                            \
  X(findNextLabel, 223)                                                                                                \
  X(findClearLabel, 224)                                                                                               \
  X(maxLines, 225)                                                                                                     \
  X(maxBytes, 226)                                                                                                     \
  X(maxBatchBytes, 227)                                                                                                \
  X(maxRecordBytes, 228)                                                                                               \
  X(followTail, 229)                                                                                                   \
  X(searchStrategy, 230)                                                                                               \
  X(arrows, 231)                                                                                                       \
  X(arrowDelay, 232)                                                                                                   \
  X(arrowRepeat, 233)                                                                                                  \
  X(scrollbar.horizontal.backward, 234)                                                                                \
  X(scrollbar.horizontal.forward, 235)                                                                                 \
  X(scrollbar.vertical.backward, 236)                                                                                  \
  X(scrollbar.vertical.forward, 237)                                                                                   \
  X(scrollbar.trackPattern, 238)                                                                                       \
  X(scrollbar.thumbPattern, 239)                                                                                       \
  X(scrollbar.arrowPattern, 240)                                                                                       \
  X(scrollbar.horizontal.thumbStart, 241)                                                                              \
  X(scrollbar.horizontal.thumbBody, 242)                                                                               \
  X(scrollbar.horizontal.thumbEnd, 243)                                                                                \
  X(scrollbar.horizontal.thumbSingle, 244)                                                                             \
  X(scrollbar.vertical.thumbStart, 245)                                                                                \
  X(scrollbar.vertical.thumbBody, 246)                                                                                 \
  X(scrollbar.vertical.thumbEnd, 247)                                                                                  \
  X(scrollbar.vertical.thumbSingle, 248)                                                                               \
  X(glyphProfile, 249)                                                                                                 \
  X(glyphFallback, 250)                                                                                                \
  X(fitWidth, 251)                                                                                                     \
  X(fitHeight, 252)                                                                                                    \
  X(flexX, 253)                                                                                                        \
  X(flexY, 254)                                                                                                        \
  X(minWidth, 255)                                                                                                     \
  X(maxWidth, 256)                                                                                                     \
  X(minHeight, 257)                                                                                                    \
  X(maxHeight, 258)                                                                                                    \
  X(radioInitial.enabled, 259)                                                                                         \
  X(radioInitial.index, 260)                                                                                           \
  X(step, 261)                                                                                                         \
  X(pageSteps, 262)                                                                                                    \
  X(radioSelectionMode, 263)

#define PORTALS_CONTROL_LEAVES(X)                                                                                      \
  PORTALS_CONTROL_BASE_LEAVES(X)                                                                                       \
  PORTALS_CONTROL_LAYOUT_LEAVES(X)                                                                                     \
  PORTALS_CONTROL_FRAME_BASE_LEAVES(X)                                                                                 \
  PORTALS_CONTROL_VIEW_LEAVES(X)                                                                                       \
  PORTALS_CONTROL_DIALOG_BASE_LEAVES(X)                                                                                \
  PORTALS_CONTROL_COMPOSITE_LEAVES(X)                                                                                  \
  PORTALS_CONTROL_SECURE_EDITOR_LEAVES(X)                                                                              \
  PORTALS_CONTROL_FRAME_DETAIL_LEAVES(X)                                                                               \
  PORTALS_CONTROL_DIALOG_ACTION_LEAVES(X)                                                                              \
  PORTALS_CONTROL_TITLE_DECORATION_LEAVES(X)                                                                           \
  PORTALS_CONTROL_SPINNER_LEAVES(X)                                                                                    \
  PORTALS_CONTROL_SCROLLBAR_LEAVES(X)

#define PORTALS_DOCUMENT_LEAVES(X)                                                                                     \
  X(documentSettings().file, 264)                                                                                      \
  X(documentSettings().lineNumbers, 265)                                                                               \
  X(documentSettings().wrap, 266)                                                                                      \
  X(documentSettings().encoding, 267)                                                                                  \
  X(documentSettings().fastScroll, 268)                                                                                \
  X(documentSettings().fastKeyModifier, 269)                                                                           \
  X(documentSettings().fastWheelModifier, 270)                                                                         \
  X(documentSettings().mode, 271)                                                                                      \
  X(documentSettings().hexBytesPerRow, 272)                                                                            \
  X(documentSettings().hexGroupSize, 273)                                                                              \
  X(documentSettings().hexUppercase, 274)                                                                              \
  X(documentSettings().hexShowAscii, 275)                                                                              \
  X(documentSettings().hexAutoFit, 276)                                                                                \
  X(documentSettings().language, 277)                                                                                  \
  X(documentSettings().syntax, 278)                                                                                    \
  X(documentSettings().maxAutoHighlightBytes, 279)                                                                     \
  X(documentSettings().tailWorkTurns, 280)

#define PORTALS_SLIDER_LEAVES(X)                                                                                       \
  X(sliderSkin, 281)                                                                                                   \
  X(sliderTrack, 282)                                                                                                  \
  X(sliderFill, 283)                                                                                                   \
  X(sliderThumb, 284)

#define PORTALS_MASK_LEAVES(X) X(mask, 285)

#define PORTALS_DIALOG_FRAME_LEAVES(X)                                                                                 \
  X(dialog.titlePlacement, 286)                                                                                        \
  X(dialog.frame.pattern, 287)                                                                                         \
  X(dialog.frame.titleDecoration, 288)                                                                                 \
  X(dialog.frame.titleAlignment, 289)                                                                                  \
  X(dialog.frame.maxTitleBytes, 290)

#define LEAF_INDEX(field, index) index,
constexpr auto LEAF_INDICES = std::to_array<std::size_t>(
  {PORTALS_CONTROL_LEAVES(LEAF_INDEX) PORTALS_DOCUMENT_LEAVES(LEAF_INDEX) PORTALS_SLIDER_LEAVES(LEAF_INDEX)
     PORTALS_MASK_LEAVES(LEAF_INDEX) PORTALS_DIALOG_FRAME_LEAVES(LEAF_INDEX)});
#undef LEAF_INDEX
static_assert(LEAF_INDICES.size() == detail::CONTROL_PROPERTY_COUNT);
static_assert([] {
  for (std::size_t index = 0; index < LEAF_INDICES.size(); ++index) {
    if (LEAF_INDICES[index] != index) {
      return false;
    }
  }

  return true;
}());

template <class Visitor> void visitLeaves(const ControlSettings &settings, Visitor &&visitor) {
#define VISIT(field, index) visitor(index, settings.field);
  PORTALS_CONTROL_LEAVES(VISIT)
  PORTALS_DOCUMENT_LEAVES(VISIT)
  PORTALS_SLIDER_LEAVES(VISIT) PORTALS_MASK_LEAVES(VISIT) PORTALS_DIALOG_FRAME_LEAVES(VISIT)
#undef VISIT
}

std::size_t mergedLeafCount(const ControlSettings &left, const ControlSettings &right) {
  auto present = detail::controlSettingsPresenceSet(left);
  const bool width = right.width || right.fitWidth || right.flexX || right.flex;
  const bool height = right.height || right.fitHeight || right.flexY || right.flex;

  if ((width || height) && left.flex) {
    present.reset(3);
    present.set(253);
    present.set(254);
  }

  if (width) {
    present.reset(1);
    present.reset(251);
    present.reset(253);
  }

  if (height) {
    present.reset(2);
    present.reset(252);
    present.reset(254);
  }

  return (present | detail::controlSettingsPresenceSet(right)).count();
}

// An unordered settings source has one request per axis. A higher source replaces that
// request as a unit, while retaining the independent bounds and the other flex axis.
void replaceSizingModes(ControlSettings &target, const ControlSettings &patch) {
  const bool width = patch.width || patch.fitWidth || patch.flexX || patch.flex;
  const bool height = patch.height || patch.fitHeight || patch.flexY || patch.flex;

  if (!width && !height) {
    return;
  }

  if (target.flex) {
    const auto source = sourceFor(target, "flex");

    target.flexX = target.flexY = target.flex;
    target.flex.reset();
    std::erase_if(target.origins, [](const auto &origin) {
      return origin.path == "flex";
    });
    target.origins.push_back({"flexX", source});
    target.origins.push_back({"flexY", source});
  }

  if (width) {
    target.width.reset();
    target.fitWidth.reset();
    target.flexX.reset();
  }

  if (height) {
    target.height.reset();
    target.fitHeight.reset();
    target.flexY.reset();
  }

  std::erase_if(target.origins, [&](const auto &origin) {
    return (width && (origin.path == "width" || origin.path == "fitWidth" || origin.path == "flexX")) ||
           (height && (origin.path == "height" || origin.path == "fitHeight" || origin.path == "flexY"));
  });
}

void merge(ControlSettings &target, const ControlSettings &patch) {
  replaceSizingModes(target, patch);

  const auto assign = [&](auto &destination, const auto &value, std::size_t index) {
    if (!value) {
      return;
    }

    destination = value;
    const auto path = PROPERTIES[index].path;
    auto found = std::ranges::find(target.origins, path, &ControlPropertyOrigin::path);

    if (found == target.origins.end()) {
      ControlPropertyOrigin provenance;
      provenance.path = path;
      provenance.source = sourceFor(patch, path);
      target.origins.push_back(provenance);
    } else {
      found->source = sourceFor(patch, path);
    }
  };
#define ASSIGN(field, index) assign(target.field, patch.field, index);
  PORTALS_CONTROL_LEAVES(ASSIGN)
  PORTALS_SLIDER_LEAVES(ASSIGN)
  PORTALS_MASK_LEAVES(ASSIGN)
  PORTALS_DIALOG_FRAME_LEAVES(ASSIGN)
#undef ASSIGN
  if (patch.document) {
    auto document = std::make_shared<ControlDocumentSettings>(target.documentSettings());
    const auto &source = patch.documentSettings();
    assign(document->file, source.file, 264);
    assign(document->lineNumbers, source.lineNumbers, 265);
    assign(document->wrap, source.wrap, 266);
    assign(document->encoding, source.encoding, 267);
    assign(document->language, source.language, 277);
    assign(document->syntax, source.syntax, 278);
    assign(document->maxAutoHighlightBytes, source.maxAutoHighlightBytes, 279);
    assign(document->tailWorkTurns, source.tailWorkTurns, 280);
    assign(document->fastScroll, source.fastScroll, 268);
    assign(document->fastKeyModifier, source.fastKeyModifier, 269);
    assign(document->fastWheelModifier, source.fastWheelModifier, 270);
    assign(document->mode, source.mode, 271);
    assign(document->hexBytesPerRow, source.hexBytesPerRow, 272);
    assign(document->hexGroupSize, source.hexGroupSize, 273);
    assign(document->hexUppercase, source.hexUppercase, 274);
    assign(document->hexShowAscii, source.hexShowAscii, 275);
    assign(document->hexAutoFit, source.hexAutoFit, 276);
    target.document = std::move(document);
  }
}

#undef PORTALS_CONTROL_LEAVES

template <class T> bool validValue(const T &value, std::size_t index) noexcept {
  if constexpr (std::same_as<T, std::int32_t>) {
    const bool positive = index == MINIMUM_THUMB_PROPERTY || index == ROW_HEIGHT_PROPERTY ||
                          index == STATUS_ROWS_PROPERTY || index == DIALOG_WIDTH_PROPERTY ||
                          index == DIALOG_HEIGHT_PROPERTY || index == NOTIFICATION_WIDTH_PROPERTY;

    return positive ? value > 0 : value >= 0;
  } else if constexpr (std::unsigned_integral<T> && !std::same_as<T, bool>) {
    if (index == 272 || index == 273) {
      return value > 0 && value <= MAX_HEX_ROW_BYTES;
    }
    if (index == 279) {
      return value > 0 && value <= std::numeric_limits<std::size_t>::max() / 1024;
    }
    if (index == 268) {
      return value > 0 && value <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    }
    return index == 155 ? value >= 2 : !POSITIVE_UNSIGNED_MASK.test(index) || value > 0;
  } else if constexpr (std::same_as<T, std::string>) {
    return (index == MASK_PROPERTY || detail::validControlLiteral(value)) && (index != 68 || !value.empty()) &&
           (index < 282 || index > 284 || (!value.empty() && value.size() <= FRAME_CUSTOM_GLYPH_MAX_BYTES)) &&
           (index < FRAME_FIRST_CUSTOM_GLYPH_PROPERTY || index > 179 ||
            (value.size() <= FRAME_CUSTOM_GLYPH_MAX_BYTES && !value.empty())) &&
           ((index != 191 && index != 192) || value.size() <= FRAME_CUSTOM_GLYPH_MAX_BYTES);
  } else if constexpr (std::same_as<T, double>) {
    return std::isfinite(value) && ((index != WHEEL_STEP_PROPERTY && index != SLIDER_STEP_PROPERTY) || value > 0);
  } else if constexpr (std::same_as<T, key::Modifier>) {
    return value == key::SHIFT || value == key::ALT || value == key::CTRL;
  } else if constexpr (std::same_as<T, DocumentViewMode>) {
    return value == DocumentViewMode::TEXT || value == DocumentViewMode::HEX;
  } else if constexpr (std::same_as<T, DocumentSyntaxPolicy>) {
    return value >= DocumentSyntaxPolicy::AUTO && value <= DocumentSyntaxPolicy::EXACT;
  } else if constexpr (std::same_as<T, DocumentEncoding>) {
    return value >= DocumentEncoding::UNRESOLVED && value <= DocumentEncoding::WINDOWS1252;
  } else if constexpr (std::same_as<T, ToastPlacement>) {
    return value == ToastPlacement::BOTTOM_END || value == ToastPlacement::TOP_END ||
           value == ToastPlacement::BOTTOM_START || value == ToastPlacement::TOP_START;
  } else if constexpr (std::same_as<T, ToastOverflowPolicy>) {
    return value == ToastOverflowPolicy::DROP_OLDEST_PENDING || value == ToastOverflowPolicy::REJECT_NEW;
  } else if constexpr (std::same_as<T, MessageChoice>) {
    return value == MessageChoice::ACKNOWLEDGE || value == MessageChoice::CONFIRM || value == MessageChoice::SAVE ||
           value == MessageChoice::DISCARD || value == MessageChoice::CANCEL || value == MessageChoice::YES ||
           value == MessageChoice::NO;
  } else if constexpr (std::same_as<T, DialogButtons>) {
    return detail::dialogButtonPreset(value).has_value();
  } else if constexpr (std::same_as<T, DialogClosePlacement>) {
    return value == DialogClosePlacement::START || value == DialogClosePlacement::END;
  } else if constexpr (std::same_as<T, DialogTitlePlacement>) {
    return value == DialogTitlePlacement::HEADING || value == DialogTitlePlacement::FRAME;
  } else if constexpr (std::same_as<T, DialogMode>) {
    return value == DialogMode::MODAL || value == DialogMode::NON_MODAL;
  } else if constexpr (std::same_as<T, DialogPlacement>) {
    return value == DialogPlacement::CENTER || value == DialogPlacement::BELOW_START ||
           value == DialogPlacement::ABOVE_START;
  } else if constexpr (std::same_as<T, DataContentPolicy>) {
    return value == DataContentPolicy::KEEP_BODY || value == DataContentPolicy::REPLACE;
  } else if constexpr (std::same_as<T, ChartMode>) {
    return value == ChartMode::LINE || value == ChartMode::CANDLES || value == ChartMode::BARS ||
           value == ChartMode::OHLC;
  } else if constexpr (std::same_as<T, ChartGlyphSet>) {
    return value == ChartGlyphSet::ASCII || value == ChartGlyphSet::BOX_DRAWING || value == ChartGlyphSet::BLOCKS;
  } else if constexpr (std::same_as<T, ScrollAxis>) {
    return value == ScrollAxis::HORIZONTAL || value == ScrollAxis::VERTICAL;
  } else if constexpr (std::same_as<T, ScrollBarPolicy>) {
    return value == ScrollBarPolicy::NEVER || value == ScrollBarPolicy::AUTO || value == ScrollBarPolicy::ALWAYS;
  } else if constexpr (std::same_as<T, ScrollPlacement>) {
    return value == ScrollPlacement::RESERVED || value == ScrollPlacement::OVERLAY ||
           value == ScrollPlacement::ON_FRAME;
  } else if constexpr (std::same_as<T, ButtonChrome>) {
    return value == ButtonChrome::BRACKETS || value == ButtonChrome::NONE;
  } else if constexpr (std::same_as<T, SearchStrategy>) {
    return value == SearchStrategy::PREFIX || value == SearchStrategy::FUZZY_PREFIX;
  } else if constexpr (std::same_as<T, SpinnerPreset>) {
    return static_cast<std::size_t>(value) < SPINNER_PRESET_NAMES.size();
  } else if constexpr (std::same_as<T, SpinnerDirection>) {
    return value == SpinnerDirection::FORWARD || value == SpinnerDirection::REVERSE;
  } else if constexpr (std::same_as<T, FramePattern>) {
    return value == FramePattern::SINGLE || value == FramePattern::ROUNDED || value == FramePattern::DOUBLE ||
           value == FramePattern::HEAVY || value == FramePattern::ASCII;
  } else if constexpr (std::same_as<T, ScrollbarPattern>) {
    return value >= ScrollbarPattern::LEGACY && value <= ScrollbarPattern::FRACTIONAL_BLOCK;
  } else if constexpr (std::same_as<T, ScrollbarThumbPattern>) {
    return value >= ScrollbarThumbPattern::LEGACY && value <= ScrollbarThumbPattern::FRACTIONAL_BLOCK;
  } else if constexpr (std::same_as<T, ScrollbarArrowPattern>) {
    return value >= ScrollbarArrowPattern::LEGACY && value <= ScrollbarArrowPattern::ASCII;
  } else if constexpr (std::same_as<T, GlyphProfile>) {
    return value >= GlyphProfile::DEFAULT && value <= GlyphProfile::NF_BACKSLASH;
  } else if constexpr (std::same_as<T, GlyphFallback>) {
    return value >= GlyphFallback::UNICODE_GLYPHS && value <= GlyphFallback::ASCII;
  } else if constexpr (std::same_as<T, TitleDecoration>) {
    return value >= TitleDecoration::NONE && value <= TitleDecoration::PROFILE;
  } else if constexpr (std::same_as<T, FrameTitleAlignment>) {
    return value == FrameTitleAlignment::START || value == FrameTitleAlignment::CENTER ||
           value == FrameTitleAlignment::END;
  } else if constexpr (std::same_as<T, PrimitiveGlyphs>) {
    return value == PrimitiveGlyphs{} || value == PrimitiveGlyphs::ASCII;
  } else if constexpr (std::same_as<T, GridFlow>) {
    return value == GridFlow::ROW_MAJOR || value == GridFlow::COLUMN_MAJOR;
  } else if constexpr (std::same_as<T, LayoutAlign>) {
    return value == LayoutAlign::START || value == LayoutAlign::CENTER || value == LayoutAlign::END ||
           value == LayoutAlign::STRETCH;
  } else if constexpr (std::same_as<T, LayoutOverflow>) {
    return value == LayoutOverflow::CLIP;
  } else if constexpr (std::same_as<T, CheckState>) {
    return value == CheckState::UNCHECKED || value == CheckState::CHECKED || value == CheckState::MIXED;
  } else if constexpr (std::same_as<T, CheckCycle>) {
    return value == CheckCycle::TWO_STATE || value == CheckCycle::THREE_STATE;
  } else if constexpr (std::same_as<T, RadioSelectionMode>) {
    return value == RadioSelectionMode::ON_ACTIVATION || value == RadioSelectionMode::IMMEDIATE;
  } else if constexpr (std::same_as<T, EditMode>) {
    return value == EditMode::IMMEDIATE || value == EditMode::ON_COMPLETION || value == EditMode::EXPLICIT;
  } else if constexpr (std::same_as<T, ProgrammaticChange>) {
    return value == ProgrammaticChange::RECORD || value == ProgrammaticChange::RESET_BASELINE;
  } else if constexpr (std::same_as<T, LineEditDisplayMode>) {
    return value == LineEditDisplayMode::NORMAL || value == LineEditDisplayMode::PASSWORD ||
           value == LineEditDisplayMode::NO_ECHO;
  } else if constexpr (std::same_as<T, SecureStringStorage>) {
    return value == SecureStringStorage::NATIVE_GUARDED || value == SecureStringStorage::WIPE_ONLY;
  } else if constexpr (std::same_as<T, PasswordPastePolicy>) {
    return value == PasswordPastePolicy::DISABLED || value == PasswordPastePolicy::ENABLED;
  } else {
    return true;
  }
}

std::expected<void, ControlContextError> validateSettings(const ControlSettings &settings, std::string_view type,
                                                          Mask mask, bool fixedCycle, ControlContextLimits limits) {
  if (settings.origins.size() > PROPERTIES.size()) {
    return std::unexpected(error(Code::DUPLICATE_PROPERTY, type));
  }

  for (std::size_t index = 0; index < settings.origins.size(); ++index) {
    const auto &origin = settings.origins[index];

    if (propertyIndex(origin.path) == PROPERTIES.size()) {
      return std::unexpected(error(Code::UNKNOWN_PROPERTY, type, origin.path, origin.source));
    }

    for (std::size_t previous = 0; previous < index; ++previous) {
      if (settings.origins[previous].path == origin.path) {
        return std::unexpected(error(Code::DUPLICATE_PROPERTY, type, origin.path, origin.source));
      }
    }
  }

  std::optional<ControlContextError> failure;
  std::size_t count = 0;
  visitLeaves(settings, [&](std::size_t index, const auto &value) {
    if (!value || failure) {
      return;
    }

    const auto &descriptor = PROPERTIES[index];
    std::optional<Code> code;

    if (!mask.test(index)) {
      code = Code::UNSUPPORTED_PROPERTY;
    } else if (descriptor.depth > limits.maxStructDepth) {
      code = Code::STRUCT_DEPTH_LIMIT;
    } else if (!validValue(*value, index)) {
      code = Code::INVALID_VALUE;
    }

    if constexpr (std::same_as<std::remove_cvref_t<decltype(*value)>, std::string>) {
      if (!code && index == SELECTOR_SHORTCUT_PROPERTY) {
        const auto parsed = parseShortcut(*value);

        if (!parsed) {
          code = parsed.error().cause == ShortcutErrorKind::NO_MEMORY ? Code::NO_MEMORY : Code::INVALID_VALUE;
        }
      }
    }

    if (!code && ++count > limits.maxMaterializedLeaves) {
      code = Code::MATERIALIZED_LEAF_LIMIT;
    }

    if (code) {
      failure = error(*code, type, descriptor.path, sourceFor(settings, descriptor.path));
    }
  });

  if (failure) {
    return std::unexpected(*failure);
  }

  if (detail::sizeModeConflict(settings)) {
    return std::unexpected(error(Code::INVALID_VALUE, type, "sizing", settings.origin));
  }

  if (mask == PASSWORD_MASK) {
    const auto rejected = [&](std::string_view path) {
      return std::unexpected(error(Code::INVALID_VALUE, type, path, sourceFor(settings, path)));
    };
    if (settings.text && !settings.text->isEmptyLiteral()) {
      return rejected("text");
    }
    if (settings.displayMode == LineEditDisplayMode::NORMAL) {
      return rejected("displayMode");
    }
    if (settings.securePolicy.maxBytes && *settings.securePolicy.maxBytes > MAX_SECRET_BYTES) {
      return rejected("securePolicy.maxBytes");
    }
    if (settings.securePolicy.storage == SecureStringStorage::WIPE_ONLY) {
      return rejected("securePolicy.storage");
    }
    if (settings.securePolicy.encryptWhileIdle == false) {
      return rejected("securePolicy.encryptWhileIdle");
    }
  }

  if (mask == MASKED_INPUT_MASK && settings.displayMode && settings.displayMode != LineEditDisplayMode::NORMAL) {
    return std::unexpected(error(Code::INVALID_VALUE, type, "displayMode", sourceFor(settings, "displayMode")));
  }

  if (mask == SPINNER_MASK && settings.spinnerAlignment == LayoutAlign::STRETCH) {
    return std::unexpected(error(Code::INVALID_VALUE, type, "alignment", sourceFor(settings, "alignment")));
  }

  if (mask == MESSAGE_MASK) {
    if (settings.dialog.mode && *settings.dialog.mode != DialogMode::MODAL) {
      return std::unexpected(error(Code::INVALID_VALUE, type, "dialog.mode", sourceFor(settings, "dialog.mode")));
    }
    if (settings.dialog.closeOnEscape == false) {
      return std::unexpected(
        error(Code::INVALID_VALUE, type, "dialog.closeOnEscape", sourceFor(settings, "dialog.closeOnEscape")));
    }
  }

  if ((mask == THEME_SELECTOR_MASK || mask == THEME_CATALOG_MASK) && settings.dialog.mode &&
      *settings.dialog.mode != DialogMode::MODAL) {
    return std::unexpected(error(Code::INVALID_VALUE, type, "dialog.mode", sourceFor(settings, "dialog.mode")));
  }

  if (fixedCycle && settings.cycle && *settings.cycle != CheckCycle::THREE_STATE) {
    return std::unexpected(error(Code::FIXED_CYCLE, type, "cycle", sourceFor(settings, "cycle")));
  }

  return {};
}
} // namespace

namespace detail {
void freezeControlDocumentSettings(ControlSettings &settings) {
  if (settings.document) {
    settings.document = std::make_shared<const ControlDocumentSettings>(*settings.document);
  }
}

void mergeRecipeControlSettings(ControlSettings &target, const ControlSettings &patch) {
  replaceSizingModes(target, patch);

  const auto apply = [](auto &destination, const auto &source) {
    if (source) {
      destination = source;
    }
  };
#define ASSIGN_RECIPE(field, index) apply(target.field, patch.field);
  PORTALS_CONTROL_BASE_LEAVES(ASSIGN_RECIPE)
  PORTALS_CONTROL_SECURE_EDITOR_LEAVES(ASSIGN_RECIPE)
  PORTALS_CONTROL_LAYOUT_LEAVES(ASSIGN_RECIPE)
  PORTALS_CONTROL_SCROLLBAR_LEAVES(ASSIGN_RECIPE)
  PORTALS_CONTROL_FRAME_BASE_LEAVES(ASSIGN_RECIPE)
  PORTALS_CONTROL_FRAME_DETAIL_LEAVES(ASSIGN_RECIPE)
  PORTALS_CONTROL_TITLE_DECORATION_LEAVES(ASSIGN_RECIPE)
  PORTALS_CONTROL_VIEW_LEAVES(ASSIGN_RECIPE)
  PORTALS_CONTROL_SPINNER_LEAVES(ASSIGN_RECIPE)
  PORTALS_CONTROL_DIALOG_BASE_LEAVES(ASSIGN_RECIPE)
  PORTALS_CONTROL_DIALOG_ACTION_LEAVES(ASSIGN_RECIPE)
  PORTALS_CONTROL_COMPOSITE_LEAVES(ASSIGN_RECIPE)
  PORTALS_SLIDER_LEAVES(ASSIGN_RECIPE)
  PORTALS_MASK_LEAVES(ASSIGN_RECIPE)
  PORTALS_DIALOG_FRAME_LEAVES(ASSIGN_RECIPE)
#undef ASSIGN_RECIPE

  if (patch.document) {
    auto document = std::make_shared<ControlDocumentSettings>(target.documentSettings());
    const auto &source = patch.documentSettings();
    apply(document->file, source.file);
    apply(document->lineNumbers, source.lineNumbers);
    apply(document->wrap, source.wrap);
    apply(document->encoding, source.encoding);
    apply(document->language, source.language);
    apply(document->syntax, source.syntax);
    apply(document->maxAutoHighlightBytes, source.maxAutoHighlightBytes);
    apply(document->tailWorkTurns, source.tailWorkTurns);
    apply(document->fastScroll, source.fastScroll);
    apply(document->fastKeyModifier, source.fastKeyModifier);
    apply(document->fastWheelModifier, source.fastWheelModifier);
    apply(document->mode, source.mode);
    apply(document->hexBytesPerRow, source.hexBytesPerRow);
    apply(document->hexGroupSize, source.hexGroupSize);
    apply(document->hexUppercase, source.hexUppercase);
    apply(document->hexShowAscii, source.hexShowAscii);
    apply(document->hexAutoFit, source.hexAutoFit);
    target.document = std::move(document);
  }
  target.origin = patch.origin;
  target.origins = patch.origins;
}

#undef PORTALS_CONTROL_BASE_LEAVES
#undef PORTALS_CONTROL_LAYOUT_LEAVES
#undef PORTALS_CONTROL_FRAME_BASE_LEAVES
#undef PORTALS_CONTROL_VIEW_LEAVES
#undef PORTALS_CONTROL_DIALOG_BASE_LEAVES
#undef PORTALS_CONTROL_COMPOSITE_LEAVES
#undef PORTALS_CONTROL_SECURE_EDITOR_LEAVES
#undef PORTALS_CONTROL_FRAME_DETAIL_LEAVES
#undef PORTALS_CONTROL_DIALOG_ACTION_LEAVES
#undef PORTALS_CONTROL_TITLE_DECORATION_LEAVES
#undef PORTALS_CONTROL_SPINNER_LEAVES
#undef PORTALS_CONTROL_SCROLLBAR_LEAVES
#undef PORTALS_SLIDER_LEAVES
#undef PORTALS_MASK_LEAVES
#undef PORTALS_DIALOG_FRAME_LEAVES

void applyFluentControlOrigins(ControlSettings &patch, const ControlSettings &previous) {
  if (previous.origin || !previous.origins.empty()) {
    patch.origin = previous.origin;
    patch.origins = previous.origins;

    const std::array fields{
      std::pair<std::string_view, bool>{"language", patch.documentSettings().language.has_value()},
      std::pair<std::string_view, bool>{"syntax", patch.documentSettings().syntax.has_value()},
      std::pair<std::string_view, bool>{"maxAutoHighlightBytes",
                                        patch.documentSettings().maxAutoHighlightBytes.has_value()},
      std::pair<std::string_view, bool>{"tailWorkTurns", patch.documentSettings().tailWorkTurns.has_value()},
      std::pair<std::string_view, bool>{"file", patch.documentSettings().file.has_value()},
      std::pair<std::string_view, bool>{"lineNumbers", patch.documentSettings().lineNumbers.has_value()},
      std::pair<std::string_view, bool>{"wrap", patch.documentSettings().wrap.has_value()},
      std::pair<std::string_view, bool>{"encoding", patch.documentSettings().encoding.has_value()},
      std::pair<std::string_view, bool>{"fastScroll", patch.documentSettings().fastScroll.has_value()},
      std::pair<std::string_view, bool>{"fastKeyModifier", patch.documentSettings().fastKeyModifier.has_value()},
      std::pair<std::string_view, bool>{"fastWheelModifier", patch.documentSettings().fastWheelModifier.has_value()},
      std::pair<std::string_view, bool>{"mode", patch.documentSettings().mode.has_value()},
      std::pair<std::string_view, bool>{"hex.bytesPerRow", patch.documentSettings().hexBytesPerRow.has_value()},
      std::pair<std::string_view, bool>{"hex.groupSize", patch.documentSettings().hexGroupSize.has_value()},
      std::pair<std::string_view, bool>{"hex.uppercase", patch.documentSettings().hexUppercase.has_value()},
      std::pair<std::string_view, bool>{"hex.showAscii", patch.documentSettings().hexShowAscii.has_value()},
      std::pair<std::string_view, bool>{"hex.autoFit", patch.documentSettings().hexAutoFit.has_value()},
      std::pair<std::string_view, bool>{"preset", patch.spinnerPreset.has_value()},
      std::pair<std::string_view, bool>{"frames", patch.spinnerFrames.has_value()},
      std::pair<std::string_view, bool>{"interval", patch.spinnerTick.has_value()},
      std::pair<std::string_view, bool>{"direction", patch.spinnerDirection.has_value()},
      std::pair<std::string_view, bool>{"alignment", patch.spinnerAlignment.has_value()},
      std::pair<std::string_view, bool>{"active", patch.spinnerActive.has_value()},
      std::pair<std::string_view, bool>{"reducedMotion", patch.spinnerReducedMotion.has_value()},
      std::pair<std::string_view, bool>{"label", patch.spinnerLabel.has_value()},
      std::pair<std::string_view, bool>{"document", patch.findDocument.has_value()},
      std::pair<std::string_view, bool>{"maxDocumentBytes", patch.findMaxDocumentBytes.has_value()},
      std::pair<std::string_view, bool>{"maxMatches", patch.findMaxMatches.has_value()},
      std::pair<std::string_view, bool>{"previousLabel", patch.findPreviousLabel.has_value()},
      std::pair<std::string_view, bool>{"nextLabel", patch.findNextLabel.has_value()},
      std::pair<std::string_view, bool>{"clearLabel", patch.findClearLabel.has_value()},
      std::pair<std::string_view, bool>{"searchStrategy", patch.searchStrategy.has_value()},
      std::pair<std::string_view, bool>{"help", patch.fieldHelp.has_value()},
      std::pair<std::string_view, bool>{"required", patch.fieldRequired.has_value()},
      std::pair<std::string_view, bool>{"requiredMessage", patch.fieldRequiredMessage.has_value()},
      std::pair<std::string_view, bool>{"maxFrames", patch.spinnerMaxFrames.has_value()},
      std::pair<std::string_view, bool>{"maxFrameBytes", patch.spinnerMaxFrameBytes.has_value()},
      std::pair<std::string_view, bool>{"maxFrameCells", patch.spinnerMaxFrameCells.has_value()},
      std::pair<std::string_view, bool>{"chrome", patch.chrome.has_value()},
      std::pair<std::string_view, bool>{"glyphs", patch.glyphs.has_value()},
      std::pair<std::string_view, bool>{"glyphProfile", patch.glyphProfile.has_value()},
      std::pair<std::string_view, bool>{"glyphFallback", patch.glyphFallback.has_value()},
      std::pair<std::string_view, bool>{"maxPaintCells", patch.maxPaintCells.has_value()},
      std::pair<std::string_view, bool>{"value", patch.value.has_value()},
      std::pair<std::string_view, bool>{"minimum", patch.minimum.has_value()},
      std::pair<std::string_view, bool>{"maximum", patch.maximum.has_value()},
      std::pair<std::string_view, bool>{"preferredWidth", patch.preferredWidth.has_value()},
      std::pair<std::string_view, bool>{"step", patch.step.has_value()},
      std::pair<std::string_view, bool>{"pageSteps", patch.pageSteps.has_value()},
      std::pair<std::string_view, bool>{"skin", patch.sliderSkin.has_value()},
      std::pair<std::string_view, bool>{"glyphs.track", patch.sliderTrack.has_value()},
      std::pair<std::string_view, bool>{"glyphs.fill", patch.sliderFill.has_value()},
      std::pair<std::string_view, bool>{"glyphs.thumb", patch.sliderThumb.has_value()},
      std::pair<std::string_view, bool>{"readOnly", patch.readOnly.has_value()},
      std::pair<std::string_view, bool>{"radioInitial.enabled", patch.radioInitial.enabled.has_value()},
      std::pair<std::string_view, bool>{"radioInitial.index", patch.radioInitial.index.has_value()},
      std::pair<std::string_view, bool>{"radioSelectionMode", patch.radioSelectionMode.has_value()},
      std::pair<std::string_view, bool>{"wheelStep", patch.wheelStep.has_value()},
      std::pair<std::string_view, bool>{"keyStep", patch.keyStep.has_value()},
      std::pair<std::string_view, bool>{"pageOverlap", patch.pageOverlap.has_value()},
      std::pair<std::string_view, bool>{"minimumThumb", patch.minimumThumb.has_value()},
      std::pair<std::string_view, bool>{"arrows", patch.arrows.has_value()},
      std::pair<std::string_view, bool>{"arrowDelay", patch.arrowDelay.has_value()},
      std::pair<std::string_view, bool>{"arrowRepeat", patch.arrowRepeat.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.horizontal.backward",
                                        patch.scrollbar.horizontal.backward.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.horizontal.forward", patch.scrollbar.horizontal.forward.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.vertical.backward", patch.scrollbar.vertical.backward.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.vertical.forward", patch.scrollbar.vertical.forward.has_value()},
      std::pair<std::string_view, bool>{"focusable", patch.focusable.has_value()},
      std::pair<std::string_view, bool>{"horizontal", patch.horizontal.has_value()},
      std::pair<std::string_view, bool>{"vertical", patch.vertical.has_value()},
      std::pair<std::string_view, bool>{"placement", patch.placement.has_value()},
      std::pair<std::string_view, bool>{"axis", patch.axis.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.pattern", patch.scrollbar.pattern.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.trackPattern", patch.scrollbar.trackPattern.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.thumbPattern", patch.scrollbar.thumbPattern.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.arrowPattern", patch.scrollbar.arrowPattern.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.horizontal.thumbStart",
                                        patch.scrollbar.horizontal.thumbStart.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.horizontal.thumbBody",
                                        patch.scrollbar.horizontal.thumbBody.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.horizontal.thumbEnd",
                                        patch.scrollbar.horizontal.thumbEnd.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.horizontal.thumbSingle",
                                        patch.scrollbar.horizontal.thumbSingle.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.vertical.thumbStart",
                                        patch.scrollbar.vertical.thumbStart.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.vertical.thumbBody", patch.scrollbar.vertical.thumbBody.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.vertical.thumbEnd", patch.scrollbar.vertical.thumbEnd.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.vertical.thumbSingle",
                                        patch.scrollbar.vertical.thumbSingle.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.ends", patch.scrollbar.ends.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.maxGlyphBytes", patch.scrollbar.maxGlyphBytes.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.horizontal.track", patch.scrollbar.horizontal.track.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.horizontal.thumb", patch.scrollbar.horizontal.thumb.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.horizontal.start", patch.scrollbar.horizontal.start.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.horizontal.end", patch.scrollbar.horizontal.end.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.vertical.track", patch.scrollbar.vertical.track.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.vertical.thumb", patch.scrollbar.vertical.thumb.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.vertical.start", patch.scrollbar.vertical.start.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.vertical.end", patch.scrollbar.vertical.end.has_value()},
      std::pair<std::string_view, bool>{"scrollbar.corner", patch.scrollbar.corner.has_value()},
      std::pair<std::string_view, bool>{"frame.enabled", patch.frame.enabled.has_value()},
      std::pair<std::string_view, bool>{"frame.glyphs", patch.frame.glyphs.has_value()},
      std::pair<std::string_view, bool>{"frame.maxPaintCells", patch.frame.maxPaintCells.has_value()},
      std::pair<std::string_view, bool>{"frame.pattern", patch.frame.pattern.has_value()},
      std::pair<std::string_view, bool>{"frame.sides.top", patch.frame.sides.top.has_value()},
      std::pair<std::string_view, bool>{"frame.sides.right", patch.frame.sides.right.has_value()},
      std::pair<std::string_view, bool>{"frame.sides.bottom", patch.frame.sides.bottom.has_value()},
      std::pair<std::string_view, bool>{"frame.sides.left", patch.frame.sides.left.has_value()},
      std::pair<std::string_view, bool>{"frame.title", patch.frame.title.has_value()},
      std::pair<std::string_view, bool>{"frame.titleAlignment", patch.frame.titleAlignment.has_value()},
      std::pair<std::string_view, bool>{"frame.maxTitleBytes", patch.frame.maxTitleBytes.has_value()},
      std::pair<std::string_view, bool>{"frame.customGlyphs.enabled", patch.frame.customGlyphs.enabled.has_value()},
      std::pair<std::string_view, bool>{"frame.customGlyphs.topLeft", patch.frame.customGlyphs.topLeft.has_value()},
      std::pair<std::string_view, bool>{"frame.customGlyphs.topRight", patch.frame.customGlyphs.topRight.has_value()},
      std::pair<std::string_view, bool>{"frame.customGlyphs.bottomLeft",
                                        patch.frame.customGlyphs.bottomLeft.has_value()},
      std::pair<std::string_view, bool>{"frame.customGlyphs.bottomRight",
                                        patch.frame.customGlyphs.bottomRight.has_value()},
      std::pair<std::string_view, bool>{"frame.customGlyphs.horizontal",
                                        patch.frame.customGlyphs.horizontal.has_value()},
      std::pair<std::string_view, bool>{"frame.customGlyphs.vertical", patch.frame.customGlyphs.vertical.has_value()},
      std::pair<std::string_view, bool>{"frame.titleDecoration", patch.frame.titleDecoration.has_value()},
      std::pair<std::string_view, bool>{"frame.customTitleDecoration.enabled",
                                        patch.frame.customTitleDecoration.enabled.has_value()},
      std::pair<std::string_view, bool>{"frame.customTitleDecoration.prefix",
                                        patch.frame.customTitleDecoration.prefix.has_value()},
      std::pair<std::string_view, bool>{"frame.customTitleDecoration.suffix",
                                        patch.frame.customTitleDecoration.suffix.has_value()},
      std::pair<std::string_view, bool>{"padding.left", patch.grid.paddingLeft.has_value()},
      std::pair<std::string_view, bool>{"padding.top", patch.grid.paddingTop.has_value()},
      std::pair<std::string_view, bool>{"padding.right", patch.grid.paddingRight.has_value()},
      std::pair<std::string_view, bool>{"padding.bottom", patch.grid.paddingBottom.has_value()},
      std::pair<std::string_view, bool>{"horizontalAlign", patch.horizontalAlign.has_value()},
      std::pair<std::string_view, bool>{"verticalAlign", patch.verticalAlign.has_value()},
      std::pair<std::string_view, bool>{"initiallyOpen", patch.initiallyOpen.has_value()},
      std::pair<std::string_view, bool>{"maxLines", patch.maxLines.has_value()},
      std::pair<std::string_view, bool>{"maxBytes", patch.maxBytes.has_value()},
      std::pair<std::string_view, bool>{"maxBatchBytes", patch.maxBatchBytes.has_value()},
      std::pair<std::string_view, bool>{"maxRecordBytes", patch.maxRecordBytes.has_value()},
      std::pair<std::string_view, bool>{"followTail", patch.followTail.has_value()},
      std::pair<std::string_view, bool>{"format.maxBytesPerBinding", patch.format.maxBytesPerBinding.has_value()},
      std::pair<std::string_view, bool>{"format.strokeSeparator", patch.format.strokeSeparator.has_value()},
      std::pair<std::string_view, bool>{"format.alternativeSeparator", patch.format.alternativeSeparator.has_value()},
      std::pair<std::string_view, bool>{"format.repeatMarker", patch.format.repeatMarker.has_value()},
      std::pair<std::string_view, bool>{"format.releaseMarker", patch.format.releaseMarker.has_value()},
      std::pair<std::string_view, bool>{"format.unknownMarker", patch.format.unknownMarker.has_value()},
      std::pair<std::string_view, bool>{"emptyText", patch.emptyText.has_value()},
      std::pair<std::string_view, bool>{"unavailableText", patch.unavailableText.has_value()},
      std::pair<std::string_view, bool>{"entrySeparator", patch.entrySeparator.has_value()},
      std::pair<std::string_view, bool>{"overflowMarker", patch.overflowMarker.has_value()},
      std::pair<std::string_view, bool>{"rowHeight", patch.rowHeight.has_value()},
      std::pair<std::string_view, bool>{"overscanRows", patch.overscanRows.has_value()},
      std::pair<std::string_view, bool>{"maxColumns", patch.maxColumns.has_value()},
      std::pair<std::string_view, bool>{"maxPreparedCells", patch.maxPreparedCells.has_value()},
      std::pair<std::string_view, bool>{"maxPreparedTextBytes", patch.maxPreparedTextBytes.has_value()},
      std::pair<std::string_view, bool>{"mode", patch.mode.has_value()},
      std::pair<std::string_view, bool>{"chartGlyphSet", patch.chartGlyphSet.has_value()},
      std::pair<std::string_view, bool>{"candleGap", patch.candleGap.has_value()},
      std::pair<std::string_view, bool>{"yRange.enabled", patch.yRange.enabled.has_value()},
      std::pair<std::string_view, bool>{"yRange.minimum", patch.yRange.minimum.has_value()},
      std::pair<std::string_view, bool>{"yRange.maximum", patch.yRange.maximum.has_value()},
      std::pair<std::string_view, bool>{"showStatus", patch.showStatus.has_value()},
      std::pair<std::string_view, bool>{"statusRows", patch.statusRows.has_value()},
      std::pair<std::string_view, bool>{"contentPolicy", patch.contentPolicy.has_value()},
      std::pair<std::string_view, bool>{"spinnerInterval", patch.spinnerInterval.has_value()},
      std::pair<std::string_view, bool>{"labels.loading", patch.labels.loading.has_value()},
      std::pair<std::string_view, bool>{"labels.empty", patch.labels.empty.has_value()},
      std::pair<std::string_view, bool>{"labels.error", patch.labels.error.has_value()},
      std::pair<std::string_view, bool>{"labels.offline", patch.labels.offline.has_value()},
      std::pair<std::string_view, bool>{"labels.refreshing", patch.labels.refreshing.has_value()},
      std::pair<std::string_view, bool>{"labels.retry", patch.labels.retry.has_value()},
      std::pair<std::string_view, bool>{"notification.capacity", patch.notification.capacity.has_value()},
      std::pair<std::string_view, bool>{"notification.maxVisible", patch.notification.maxVisible.has_value()},
      std::pair<std::string_view, bool>{"notification.placement", patch.notification.placement.has_value()},
      std::pair<std::string_view, bool>{"notification.maximumWidth", patch.notification.maximumWidth.has_value()},
      std::pair<std::string_view, bool>{"notification.margin", patch.notification.margin.has_value()},
      std::pair<std::string_view, bool>{"notification.gap", patch.notification.gap.has_value()},
      std::pair<std::string_view, bool>{"notification.overflow", patch.notification.overflow.has_value()},
      std::pair<std::string_view, bool>{"notification.refreshDeduplicated",
                                        patch.notification.refreshDeduplicated.has_value()},
      std::pair<std::string_view, bool>{"notification.reducedMotion", patch.notification.reducedMotion.has_value()},
      std::pair<std::string_view, bool>{"notification.textLimits.maxInputBytes",
                                        patch.notification.textLimits.maxInputBytes.has_value()},
      std::pair<std::string_view, bool>{"notification.textLimits.maxClusterBytes",
                                        patch.notification.textLimits.maxClusterBytes.has_value()},
      std::pair<std::string_view, bool>{"notification.textLimits.maxGraphemes",
                                        patch.notification.textLimits.maxGraphemes.has_value()},
      std::pair<std::string_view, bool>{"notification.textLimits.maxCells",
                                        patch.notification.textLimits.maxCells.has_value()},
      std::pair<std::string_view, bool>{"notification.actionLabelBytes",
                                        patch.notification.actionLabelBytes.has_value()},
      std::pair<std::string_view, bool>{"notification.dedupKeyBytes", patch.notification.dedupKeyBytes.has_value()},
      std::pair<std::string_view, bool>{"notification.maxPaintCells", patch.notification.maxPaintCells.has_value()},
      std::pair<std::string_view, bool>{"themeCatalog.maxChoices", patch.themeCatalog.maxChoices.has_value()},
      std::pair<std::string_view, bool>{"themeCatalog.maxIdBytes", patch.themeCatalog.maxIdBytes.has_value()},
      std::pair<std::string_view, bool>{"themeCatalog.maxLabelBytes", patch.themeCatalog.maxLabelBytes.has_value()},
      std::pair<std::string_view, bool>{"themeCatalog.maxDescriptionBytes",
                                        patch.themeCatalog.maxDescriptionBytes.has_value()},
      std::pair<std::string_view, bool>{"themeCatalog.maxTextBytes", patch.themeCatalog.maxTextBytes.has_value()},
      std::pair<std::string_view, bool>{"themeCatalog.textLimits.maxInputBytes",
                                        patch.themeCatalog.textLimits.maxInputBytes.has_value()},
      std::pair<std::string_view, bool>{"themeCatalog.textLimits.maxClusterBytes",
                                        patch.themeCatalog.textLimits.maxClusterBytes.has_value()},
      std::pair<std::string_view, bool>{"themeCatalog.textLimits.maxGraphemes",
                                        patch.themeCatalog.textLimits.maxGraphemes.has_value()},
      std::pair<std::string_view, bool>{"themeCatalog.textLimits.maxCells",
                                        patch.themeCatalog.textLimits.maxCells.has_value()},
      std::pair<std::string_view, bool>{"themeCatalog.initialId.enabled",
                                        patch.themeCatalog.initialId.enabled.has_value()},
      std::pair<std::string_view, bool>{"themeCatalog.initialId.value", patch.themeCatalog.initialId.value.has_value()},
      std::pair<std::string_view, bool>{"themeCatalog.layers.enabled", patch.themeCatalog.layers.enabled.has_value()},
      std::pair<std::string_view, bool>{"themeCatalog.layers.maxLayers",
                                        patch.themeCatalog.layers.maxLayers.has_value()},
      std::pair<std::string_view, bool>{"themeCatalog.layers.maxRules", patch.themeCatalog.layers.maxRules.has_value()},
      std::pair<std::string_view, bool>{"themeCatalog.layers.maxDeclarations",
                                        patch.themeCatalog.layers.maxDeclarations.has_value()},
      std::pair<std::string_view, bool>{"themeCatalog.layers.maxOwnedBytes",
                                        patch.themeCatalog.layers.maxOwnedBytes.has_value()},
      std::pair<std::string_view, bool>{"themeSelector.labels.apply", patch.themeSelector.labels.apply.has_value()},
      std::pair<std::string_view, bool>{"themeSelector.labels.cancel", patch.themeSelector.labels.cancel.has_value()},
      std::pair<std::string_view, bool>{"themeSelector.labels.closeKeepingPreview",
                                        patch.themeSelector.labels.closeKeepingPreview.has_value()},
      std::pair<std::string_view, bool>{"themeSelector.labels.emptyStatus",
                                        patch.themeSelector.labels.emptyStatus.has_value()},
      std::pair<std::string_view, bool>{"themeSelector.labels.errorStatus",
                                        patch.themeSelector.labels.errorStatus.has_value()},
      std::pair<std::string_view, bool>{"themeSelector.labels.conflictStatus",
                                        patch.themeSelector.labels.conflictStatus.has_value()},
      std::pair<std::string_view, bool>{"themeSelector.textLimits.maxInputBytes",
                                        patch.themeSelector.textLimits.maxInputBytes.has_value()},
      std::pair<std::string_view, bool>{"themeSelector.textLimits.maxClusterBytes",
                                        patch.themeSelector.textLimits.maxClusterBytes.has_value()},
      std::pair<std::string_view, bool>{"themeSelector.textLimits.maxGraphemes",
                                        patch.themeSelector.textLimits.maxGraphemes.has_value()},
      std::pair<std::string_view, bool>{"themeSelector.textLimits.maxCells",
                                        patch.themeSelector.textLimits.maxCells.has_value()},
      std::pair<std::string_view, bool>{"themeSelector.openingShortcut.enabled",
                                        patch.themeSelector.openingShortcut.enabled.has_value()},
      std::pair<std::string_view, bool>{"themeSelector.openingShortcut.value",
                                        patch.themeSelector.openingShortcut.value.has_value()},
      std::pair<std::string_view, bool>{"body", patch.body.has_value()},
      std::pair<std::string_view, bool>{"message.labels.acknowledge", patch.message.labels.acknowledge.has_value()},
      std::pair<std::string_view, bool>{"message.labels.confirm", patch.message.labels.confirm.has_value()},
      std::pair<std::string_view, bool>{"message.labels.save", patch.message.labels.save.has_value()},
      std::pair<std::string_view, bool>{"message.labels.discard", patch.message.labels.discard.has_value()},
      std::pair<std::string_view, bool>{"message.labels.cancel", patch.message.labels.cancel.has_value()},
      std::pair<std::string_view, bool>{"message.defaultChoice.enabled",
                                        patch.message.defaultChoice.enabled.has_value()},
      std::pair<std::string_view, bool>{"message.defaultChoice.value", patch.message.defaultChoice.value.has_value()},
      std::pair<std::string_view, bool>{"message.allowDestructiveDefault",
                                        patch.message.allowDestructiveDefault.has_value()},
      std::pair<std::string_view, bool>{"message.textLimits.maxInputBytes",
                                        patch.message.textLimits.maxInputBytes.has_value()},
      std::pair<std::string_view, bool>{"message.textLimits.maxClusterBytes",
                                        patch.message.textLimits.maxClusterBytes.has_value()},
      std::pair<std::string_view, bool>{"message.textLimits.maxGraphemes",
                                        patch.message.textLimits.maxGraphemes.has_value()},
      std::pair<std::string_view, bool>{"message.textLimits.maxCells", patch.message.textLimits.maxCells.has_value()},
      std::pair<std::string_view, bool>{"message.maxBodyLines", patch.message.maxBodyLines.has_value()},
      std::pair<std::string_view, bool>{"maxLayers", patch.maxLayers.has_value()},
      std::pair<std::string_view, bool>{"title", patch.title.has_value()},
      std::pair<std::string_view, bool>{"dialog.mode", patch.dialog.mode.has_value()},
      std::pair<std::string_view, bool>{"dialog.placement", patch.dialog.placement.has_value()},
      std::pair<std::string_view, bool>{"dialog.maximumPanelSize.width",
                                        patch.dialog.maximumPanelSize.width.has_value()},
      std::pair<std::string_view, bool>{"dialog.maximumPanelSize.height",
                                        patch.dialog.maximumPanelSize.height.has_value()},
      std::pair<std::string_view, bool>{"dialog.viewportMargin", patch.dialog.viewportMargin.has_value()},
      std::pair<std::string_view, bool>{"dialog.anchorGap", patch.dialog.anchorGap.has_value()},
      std::pair<std::string_view, bool>{"dialog.closeOnEscape", patch.dialog.closeOnEscape.has_value()},
      std::pair<std::string_view, bool>{"dialog.closeButton.enabled", patch.dialog.closeButton.enabled.has_value()},
      std::pair<std::string_view, bool>{"dialog.closeButton.placement", patch.dialog.closeButton.placement.has_value()},
      std::pair<std::string_view, bool>{"dialog.closeButton.focusable", patch.dialog.closeButton.focusable.has_value()},
      std::pair<std::string_view, bool>{"message.labels.yes", patch.message.labels.yes.has_value()},
      std::pair<std::string_view, bool>{"message.labels.no", patch.message.labels.no.has_value()},
      std::pair<std::string_view, bool>{"message.buttons", patch.message.buttons.has_value()},
      std::pair<std::string_view, bool>{"message.order.first", patch.message.order.first.has_value()},
      std::pair<std::string_view, bool>{"message.order.second", patch.message.order.second.has_value()},
      std::pair<std::string_view, bool>{"message.order.third", patch.message.order.third.has_value()},
      std::pair<std::string_view, bool>{"dialog.frame.glyphs", patch.dialog.frame.glyphs.has_value()},
      std::pair<std::string_view, bool>{"dialog.frame.maxPaintCells", patch.dialog.frame.maxPaintCells.has_value()},
      std::pair<std::string_view, bool>{"dialog.titlePlacement", patch.dialog.titlePlacement.has_value()},
      std::pair<std::string_view, bool>{"dialog.frame.pattern", patch.dialog.frame.pattern.has_value()},
      std::pair<std::string_view, bool>{"dialog.frame.titleDecoration", patch.dialog.frame.titleDecoration.has_value()},
      std::pair<std::string_view, bool>{"dialog.frame.titleAlignment", patch.dialog.frame.titleAlignment.has_value()},
      std::pair<std::string_view, bool>{"dialog.frame.maxTitleBytes", patch.dialog.frame.maxTitleBytes.has_value()}};

    for (const auto &[path, present] : fields) {
      if (!present) {
        continue;
      }

      auto found = std::ranges::find(patch.origins, path, &ControlPropertyOrigin::path);

      if (found == patch.origins.end()) {
        patch.origins.push_back({std::string(path), {}});
      } else {
        // A new fluent assignment must not inherit the previous resource declaration's location.
        found->source.reset();
      }
    }
  }
}

std::expected<std::optional<FrameOptions>, ManagedError>
controlFrameOptions(const ControlSettings &settings, std::optional<FrameOptions> base, WidthPolicy policy) try {
  const auto rejected = [&](std::string_view path) {
    return std::unexpected(controlContextError(error(
      Code::INVALID_VALUE, "frame", path == "frame" ? std::string_view{} : path.substr(6), sourceFor(settings, path))));
  };
  const auto &frame = settings.frame;

  if (frame.enabled == false) {
    base.reset();
  } else if (frame.enabled == true && !base) {
    base.emplace();
  }

  std::optional<std::string_view> requested;
  visitLeaves(settings, [&](std::size_t index, const auto &value) {
    if (value && FRAME_MASK.test(index) && index != 53 && !requested) {
      requested = PROPERTIES[index].path;
    }
  });

  if (!base) {
    if (requested) {
      return rejected(*requested);
    }

    return base;
  }

  auto &options = *base;
  const auto apply = [](auto &target, const auto &patch) {
    if (patch) {
      target = *patch;
    }
  };

  apply(options.border.glyphSelection.profile, settings.glyphProfile);
  apply(options.border.glyphSelection.fallback, settings.glyphFallback);
  apply(options.border.glyphs, frame.glyphs);
  apply(options.border.maxPaintCells, frame.maxPaintCells);
  apply(options.pattern, frame.pattern);
  apply(options.sides.top, frame.sides.top);
  apply(options.sides.right, frame.sides.right);
  apply(options.sides.bottom, frame.sides.bottom);
  apply(options.sides.left, frame.sides.left);
  apply(options.titleAlignment, frame.titleAlignment);
  apply(options.maxTitleBytes, frame.maxTitleBytes);
  apply(options.titleDecoration, frame.titleDecoration);

  const auto &ends = frame.customTitleDecoration;

  if (ends.enabled == false) {
    options.customTitleDecoration.reset();
  } else if (ends.enabled == true && !options.customTitleDecoration) {
    options.customTitleDecoration.emplace();
  }

  if ((ends.prefix || ends.suffix) && !options.customTitleDecoration) {
    return rejected(ends.prefix ? "frame.customTitleDecoration.prefix" : "frame.customTitleDecoration.suffix");
  }

  if (options.customTitleDecoration) {
    apply(options.customTitleDecoration->prefix, ends.prefix);
    apply(options.customTitleDecoration->suffix, ends.suffix);
  }

  if (!validValue(options.titleDecoration, 189)) {
    return rejected("frame.titleDecoration");
  }

  if (!options.maxTitleBytes) {
    return rejected("frame.maxTitleBytes");
  }

  const auto &glyphs = frame.customGlyphs;

  if (glyphs.enabled == false) {
    options.customGlyphs.reset();
  } else if (glyphs.enabled == true && !options.customGlyphs) {
    options.customGlyphs.emplace();
  }

  struct GlyphLeaf {
    std::string FrameGlyphs::*effective;
    std::optional<std::string> ControlFrameGlyphSettings::*patch;
    std::string_view path;
  };

  constexpr std::array GLYPH_LEAVES{
    GlyphLeaf{&FrameGlyphs::topLeft, &ControlFrameGlyphSettings::topLeft, "frame.customGlyphs.topLeft"},
    GlyphLeaf{&FrameGlyphs::topRight, &ControlFrameGlyphSettings::topRight, "frame.customGlyphs.topRight"},
    GlyphLeaf{&FrameGlyphs::bottomLeft, &ControlFrameGlyphSettings::bottomLeft, "frame.customGlyphs.bottomLeft"},
    GlyphLeaf{&FrameGlyphs::bottomRight, &ControlFrameGlyphSettings::bottomRight, "frame.customGlyphs.bottomRight"},
    GlyphLeaf{&FrameGlyphs::horizontal, &ControlFrameGlyphSettings::horizontal, "frame.customGlyphs.horizontal"},
    GlyphLeaf{&FrameGlyphs::vertical, &ControlFrameGlyphSettings::vertical, "frame.customGlyphs.vertical"}};

  for (const auto &leaf : GLYPH_LEAVES) {
    const auto &patch = glyphs.*leaf.patch;

    if (patch && !options.customGlyphs) {
      return rejected(leaf.path);
    }

    if (options.customGlyphs) {
      auto &effective = (*options.customGlyphs).*leaf.effective;

      apply(effective, patch);

      if (effective.empty() || effective.size() > FRAME_CUSTOM_GLYPH_MAX_BYTES) {
        return rejected(leaf.path);
      }
    }
  }

  if (frame.title) {
    TextLimits limits;
    limits.max_input_bytes = options.maxTitleBytes;
    auto title = frame.title->resolve(policy, limits);

    if (!title) {
      auto failure =
        controlContextError(error(Code::INVALID_VALUE, "frame", "title", sourceFor(settings, "frame.title")));

      if (const auto *text = std::get_if<TextError>(&title.error())) {
        failure.text = *text;
      } else {
        failure.resource = std::get<TextResourceError>(title.error());
      }

      return std::unexpected(std::move(failure));
    }

    options.title = title->bytes();
  }

  if (!validValue(options.border.glyphs, 54)) {
    return rejected("frame.glyphs");
  }

  if (!options.border.maxPaintCells) {
    return rejected("frame.maxPaintCells");
  }

  if (!validValue(options.pattern, 165)) {
    return rejected("frame.pattern");
  }

  if (!validValue(options.titleAlignment, 171)) {
    return rejected("frame.titleAlignment");
  }

  if (options.title.size() > options.maxTitleBytes) {
    return rejected("frame.title");
  }

  if (auto checked = Border::validateFrame(options); !checked) {
    return rejected("frame");
  }

  return base;
} catch (const std::bad_alloc &) {
  return std::unexpected(ManagedError{ManagedPhase::MOUNT, {}, TreeError::NO_MEMORY, {}, {}});
} catch (const std::length_error &) {
  return std::unexpected(ManagedError{ManagedPhase::MOUNT, {}, TreeError::NO_MEMORY, {}, {}});
}

std::uint32_t controlSettingsPresence(const ControlSettings &settings) noexcept {
  const auto presence = controlSettingsPresenceSet(settings);
  constexpr ControlPropertyPresence LOW_BITS{0xffffffffULL};

  return static_cast<std::uint32_t>((presence & LOW_BITS).to_ullong());
}

ControlPropertyPresence controlSettingsPresenceSet(const ControlSettings &settings) noexcept {
  Mask mask{};
  visitLeaves(settings, [&](std::size_t index, const auto &value) {
    if (value) {
      mask.set(index);
    }
  });

  return mask;
}
} // namespace detail

struct ControlContext::Data {
  struct Entry {
    ~Entry() = default;

    std::string name = std::string(0, '\0');
    std::string base = std::string(0, '\0');
    ControlSettings settings;
  };

  struct Schema {
    ~Schema() = default;

    std::string name = std::string(0, '\0');
    Mask mask{};
    detail::ControlFactoryKind factoryKind{detail::ControlFactoryKind::USER};
  };

  std::optional<Schema> fallback;
  std::array<std::optional<Schema>, 3> primitiveFallbacks;
  std::array<std::optional<Schema>, 4> scrollFallbacks;
  std::optional<Schema> overlayFallback;
  std::optional<Schema> dataStateFallback;
  std::optional<Schema> messageFallback;
  std::optional<Schema> notificationFallback;
  std::optional<Schema> selectorFallback;
  std::optional<Schema> catalogFallback;
  bool catalogRecipient{};
  std::array<std::optional<Schema>, 2> dialogFallbacks;
  std::array<std::optional<Schema>, 2> keyHelpFallbacks;
  std::array<std::optional<Schema>, 3> virtualViewFallbacks;
  std::vector<Entry> definitions = std::vector<Entry>(0);
  std::vector<Entry> defaults = std::vector<Entry>(0);
  std::vector<Schema> schemas = std::vector<Schema>(0);
};

namespace {
struct Chain {
  ~Chain() = default;

  std::vector<std::string_view> names = std::vector<std::string_view>(0);
  std::string_view base;
  Mask mask{};
  bool fixedCycle{};
  std::vector<std::string_view> styleNames = std::vector<std::string_view>(0);
  bool catalogFamily{};
  detail::ControlFactoryKind factoryKind{detail::ControlFactoryKind::USER};
};

template <class Data> auto definition(const Data &data, std::string_view name) {
  return std::ranges::find(data.definitions, name, &Data::Entry::name);
}

template <class Data> const typename Data::Schema *fallbackFor(const Data &data, std::string_view name) {
  if (data.catalogFallback && data.catalogFallback->name == name) {
    return &*data.catalogFallback;
  }
  if (data.selectorFallback && data.selectorFallback->name == name) {
    return &*data.selectorFallback;
  }
  if (data.notificationFallback && data.notificationFallback->name == name) {
    return &*data.notificationFallback;
  }
  if (data.messageFallback && data.messageFallback->name == name) {
    return &*data.messageFallback;
  }
  if (data.dataStateFallback && data.dataStateFallback->name == name) {
    return &*data.dataStateFallback;
  }
  if (data.overlayFallback && data.overlayFallback->name == name) {
    return &*data.overlayFallback;
  }
  if (data.fallback && data.fallback->name == name) {
    return &*data.fallback;
  }

  for (const auto &fallback : data.dialogFallbacks) {
    if (fallback && fallback->name == name) {
      return &*fallback;
    }
  }

  for (const auto &fallback : data.primitiveFallbacks) {
    if (fallback && fallback->name == name) {
      return &*fallback;
    }
  }

  for (const auto &fallback : data.scrollFallbacks) {
    if (fallback && fallback->name == name) {
      return &*fallback;
    }
  }

  for (const auto &fallback : data.keyHelpFallbacks) {
    if (fallback && fallback->name == name) {
      return &*fallback;
    }
  }

  for (const auto &fallback : data.virtualViewFallbacks) {
    if (fallback && fallback->name == name) {
      return &*fallback;
    }
  }

  return nullptr;
}

template <class Data> void catalogAncestry(const Data &data, Chain &chain) {
  const bool catalog = chain.factoryKind == detail::ControlFactoryKind::THEME_CATALOG_BINDING;
  const bool view = chain.factoryKind == detail::ControlFactoryKind::THEME_SELECTOR_BINDING;
  if (!catalog && !(view && data.catalogRecipient)) {
    return;
  }

  // Default ancestry does not add visual base types or consume a user inheritance level.
  chain.styleNames = chain.names;
  chain.catalogFamily = true;
  if (chain.names.back() == "ThemeSelector") {
    chain.names.pop_back();
    chain.names.emplace_back("ThemeSelectorCatalog");
    chain.names.emplace_back("ThemeSelector");
  } else {
    if (chain.names.back() != "ThemeSelectorCatalog") {
      chain.names.emplace_back("ThemeSelectorCatalog");
    }
    chain.names.emplace_back("ThemeSelector");
  }
  if (data.catalogRecipient) {
    chain.base = "ThemeSelectorCatalog";
  }
  chain.factoryKind = detail::ControlFactoryKind::THEME_CATALOG_BINDING;
  chain.mask = THEME_CATALOG_MASK;
}

template <class Data>
std::expected<Chain, ControlContextError> chainFor(const Data &data, std::string_view name, ControlContextLimits limits,
                                                   std::shared_ptr<const ControlSourceOrigin> origin) {
  Chain chain;
  auto current = name;
  auto declaration = name;
  std::string_view property;

  while (true) {
    if (std::ranges::find(chain.names, current) != chain.names.end()) {
      return std::unexpected(error(Code::INHERITANCE_CYCLE, declaration, property, origin));
    }

    if (!chain.names.empty() && chain.names.size() > limits.maxInheritance) {
      return std::unexpected(error(Code::INHERITANCE_LIMIT, declaration, property, origin));
    }

    chain.names.push_back(current);

    if (builtin(current)) {
      chain.base = current;
      chain.factoryKind = detail::ControlFactoryKind::EXISTING_BUILTIN;
      chain.mask = builtinMask(current);
      chain.fixedCycle = current == "ThreeState";

      if (chain.fixedCycle || current == "Switch") {
        if (chain.names.size() > limits.maxInheritance) {
          return std::unexpected(error(Code::INHERITANCE_LIMIT, declaration, property, origin));
        }

        chain.names.push_back("CheckBox");
      }

      return chain;
    }

    const auto schema = std::ranges::find(data.schemas, current, &Data::Schema::name);

    if (schema != data.schemas.end()) {
      chain.base = schema->name;
      chain.mask = schema->mask;
      chain.factoryKind = schema->factoryKind;
      catalogAncestry(data, chain);

      return chain;
    }

    const auto found = definition(data, current);

    if (found == data.definitions.end()) {
      if (const auto *fallback = fallbackFor(data, current)) {
        chain.base = fallback->name;
        chain.mask = fallback->mask;
        chain.factoryKind = fallback->factoryKind;
        catalogAncestry(data, chain);
        return chain;
      }
      return std::unexpected(error(Code::UNKNOWN_TYPE, declaration, property, origin));
    }

    declaration = found->name;
    property = "base";
    origin = found->settings.origin;
    current = found->base;
  }
}

template <class Data>
std::expected<ResolvedControl, ControlContextError>
resolveData(const Data &data, std::string_view name, const ControlSettings &instance, ControlContextLimits limits,
            std::shared_ptr<const ControlSourceOrigin> origin = {}) {
  const auto chain = chainFor(data, name, limits, origin ? origin : instance.origin);

  if (!chain) {
    return std::unexpected(chain.error());
  }

  ResolvedControl result;
  result.type = name;
  result.base = chain->base;
  result.factoryKind = chain->factoryKind;

  const auto &styleNames = chain->catalogFamily ? chain->styleNames : chain->names;
  for (std::size_t index = 1; index < styleNames.size(); ++index) {
    result.lineage.emplace_back(styleNames[index]);
  }

  const auto intrinsic = chain->base == "VBox"          ? std::string_view("Column")
                         : chain->base == "HBox"        ? std::string_view("Row")
                         : chain->base == "MaskedInput" ? std::string_view("LineEdit")
                                                        : std::string_view{};

  if (!intrinsic.empty() && intrinsic != result.type &&
      std::ranges::find(result.lineage, intrinsic) == result.lineage.end()) {
    result.lineage.emplace_back(intrinsic);
  }

  if (result.lineage.size() > limits.maxInheritance) {
    return std::unexpected(error(Code::INHERITANCE_LIMIT, name, {}, origin ? origin : instance.origin));
  }

  for (auto ancestor = chain->names.rbegin(); ancestor != chain->names.rend(); ++ancestor) {
    if (*ancestor == "ThreeState") {
      ControlSettings builtinPatch;
      builtinPatch.cycle = CheckCycle::THREE_STATE;

      if (mergedLeafCount(result.settings, builtinPatch) > limits.maxMaterializedLeaves) {
        return std::unexpected(error(Code::MATERIALIZED_LEAF_LIMIT, name));
      }

      merge(result.settings, builtinPatch);
    }

    const auto found = definition(data, *ancestor);

    if (found != data.definitions.end()) {
      const auto checked = validateSettings(found->settings, found->name, chain->mask,
                                            chain->fixedCycle && *ancestor != "CheckBox", limits);

      if (!checked) {
        return std::unexpected(checked.error());
      }

      if (mergedLeafCount(result.settings, found->settings) > limits.maxMaterializedLeaves) {
        return std::unexpected(error(Code::MATERIALIZED_LEAF_LIMIT, name));
      }

      merge(result.settings, found->settings);
    }

    const auto defaults = std::ranges::find(data.defaults, *ancestor, &Data::Entry::name);

    if (defaults != data.defaults.end()) {
      const auto checked = validateSettings(defaults->settings, defaults->name, chain->mask,
                                            chain->fixedCycle && *ancestor != "CheckBox", limits);

      if (!checked) {
        return std::unexpected(checked.error());
      }

      if (mergedLeafCount(result.settings, defaults->settings) > limits.maxMaterializedLeaves) {
        return std::unexpected(error(Code::MATERIALIZED_LEAF_LIMIT, name));
      }

      merge(result.settings, defaults->settings);
    }
  }

  const auto checked = validateSettings(instance, name, chain->mask, chain->fixedCycle, limits);

  if (!checked) {
    return std::unexpected(checked.error());
  }

  result.materializedLeaves = mergedLeafCount(result.settings, instance);

  if (result.materializedLeaves > limits.maxMaterializedLeaves) {
    return std::unexpected(error(Code::MATERIALIZED_LEAF_LIMIT, name));
  }

  merge(result.settings, instance);

  if (detail::sizeBoundsConflict(result.settings)) {
    return std::unexpected(error(Code::INVALID_VALUE, name, "sizing", result.settings.origin));
  }

  const auto &notification = result.settings.notification;

  if (notification.capacity && notification.maxVisible && *notification.maxVisible > *notification.capacity) {
    return std::unexpected(error(Code::INVALID_VALUE, name, "notification.maxVisible",
                                 sourceFor(result.settings, "notification.maxVisible")));
  }

  const auto &range = result.settings.yRange;

  // Bound-only patches still depend on receiving options, but a reversed active pair can never be valid.
  if (range.enabled != false && range.minimum && range.maximum && *range.minimum > *range.maximum) {
    return std::unexpected(
      error(Code::INVALID_VALUE, name, "yRange.maximum", sourceFor(result.settings, "yRange.maximum")));
  }

  return result;
}
} // namespace

std::span<const ControlPropertyDescriptor> controlPropertySchema(std::string_view type) noexcept {
  if (type == "Spacer" || type == "Spacing") {
    return {};
  }
  if (type == "VBox" || type == "HBox" || type == "StatusBar") {
    return SIZE_SCHEMA;
  }

  if (type == "Switch") {
    return SWITCH_SCHEMA;
  }

  if (type == "RadioGroup") {
    return RADIO_SCHEMA;
  }

  if (type == "CheckBox" || type == "ThreeState") {
    return CHECK_SCHEMA;
  }

  if (type == "FindBar") {
    return FIND_BAR_SCHEMA;
  }

  if (type == "FormField") {
    return FORM_FIELD_SCHEMA;
  }

  if (type == "ComboBox" || type == "DropDown") {
    return CHOICE_SCHEMA;
  }

  if (type == "LineEdit") {
    return EDIT_SCHEMA;
  }
  if (type == "Password") {
    return PASSWORD_SCHEMA;
  }

  if (type == "Button") {
    return BUTTON_SCHEMA;
  }

  if (type == "Border") {
    return BORDER_SCHEMA;
  }

  if (type == "Gauge") {
    return GAUGE_SCHEMA;
  }
  if (type == "SpinBox") {
    return SPIN_BOX_SCHEMA;
  }
  if (type == "MaskedInput") {
    return MASKED_INPUT_SCHEMA;
  }

  if (type == "TextArea") {
    return TEXT_AREA_SCHEMA;
  }
  if (type == "Slider") {
    return SLIDER_SCHEMA;
  }
  if (type == "Spinner") {
    return SPINNER_SCHEMA;
  }

  if (type == "ScrollArea") {
    return SCROLL_AREA_SCHEMA;
  }
  if (type == "DocumentView") {
    return DOCUMENT_VIEW_SCHEMA;
  }

  if (type == "ScrollBar") {
    return SCROLL_BAR_SCHEMA;
  }

  if (type == "LogView") {
    return LOG_VIEW_SCHEMA;
  }

  if (type == "Overlay") {
    return OVERLAY_SCHEMA;
  }

  if (type == "HelpView") {
    return HELP_VIEW_SCHEMA;
  }
  if (type == "KeyHints") {
    return KEY_HINTS_SCHEMA;
  }
  if (type == "VirtualList") {
    return VIRTUAL_LIST_SCHEMA;
  }
  if (type == "VirtualTable") {
    return VIRTUAL_TABLE_SCHEMA;
  }
  if (type == "Chart") {
    return CHART_SCHEMA;
  }
  if (type == "DataStateView") {
    return DATA_STATE_SCHEMA;
  }
  if (type == "OverlayHost") {
    return OVERLAY_HOST_SCHEMA;
  }
  if (type == "ThemeSelectorCatalog") {
    return THEME_CATALOG_SCHEMA;
  }
  if (type == "ThemeSelector") {
    return THEME_SELECTOR_SCHEMA;
  }
  if (type == "Notifications") {
    return NOTIFICATION_SCHEMA;
  }
  if (type == "MessageBox") {
    return MESSAGE_SCHEMA;
  }
  if (type == "Dialog") {
    return DIALOG_SCHEMA;
  }

  if (type == "Label") {
    return TEXT_SCHEMA;
  }

  return {};
}

namespace detail {
bool ControlContextAccess::hasDeclaredType(const ControlContext &context, std::string_view name) noexcept {
  return context.data_ && (definition(*context.data_, name) != context.data_->definitions.end() ||
                           std::ranges::find(context.data_->schemas, name, &ControlContext::Data::Schema::name) !=
                             context.data_->schemas.end());
}

bool ControlContextAccess::hasUserConfiguration(const ControlContext &context) noexcept {
  const ControlContextLimits defaults;

  return context.failure_ || context.limits_.maxDefinitions != defaults.maxDefinitions ||
         context.limits_.maxInheritance != defaults.maxInheritance ||
         context.limits_.maxStructDepth != defaults.maxStructDepth ||
         context.limits_.maxMaterializedLeaves != defaults.maxMaterializedLeaves ||
         (context.data_ &&
          (!context.data_->definitions.empty() || !context.data_->defaults.empty() || !context.data_->schemas.empty()));
}

std::span<const ControlPropertyDescriptor> ControlContextAccess::gridSchema() noexcept {
  return GRID_SCHEMA;
}

std::string_view ControlContextAccess::canonicalProperty(std::string_view property) noexcept {
  for (const auto &descriptor : PROPERTIES) {
    if (descriptor.path == property) {
      return descriptor.path;
    }

    for (const auto alias : descriptor.aliases) {
      if (alias == property) {
        return descriptor.path;
      }
    }
  }

  return property;
}

std::expected<void, ControlContextError> ControlContextAccess::installFallbackSchema(ControlContext &context) noexcept {
  if (context.failure_) {
    return std::unexpected(*context.failure_);
  }

  if (hasDeclaredType(context, "Grid") || (context.data_ && context.data_->fallback)) {
    return {};
  }

  try {
    auto next =
      context.data_ ? std::make_shared<ControlContext::Data>(*context.data_) : std::make_shared<ControlContext::Data>();
    ControlContext::Data::Schema schema;
    schema.name = "Grid";
    schema.mask = GRID_MASK;
    schema.factoryKind = ControlFactoryKind::DECLARATIVE_GRID_FALLBACK;
    next->fallback = schema;
    context.data_ = std::move(next);
    context.prepared_ = false;

    return {};
  } catch (...) {
    return std::unexpected(exceptionError());
  }
}

std::expected<void, ControlContextError> ControlContextAccess::installPrimitiveSchema(ControlContext &context,
                                                                                      std::string_view name) noexcept {
  if (context.failure_) {
    return std::unexpected(*context.failure_);
  }

  if (name != "Border" && name != "Gauge" && name != "Spinner") {
    return std::unexpected(ControlContextError{Code::UNKNOWN_TYPE, {}});
  }

  if (hasDeclaredType(context, name) || (context.data_ && fallbackFor(*context.data_, name))) {
    return {};
  }

  try {
    auto next =
      context.data_ ? std::make_shared<ControlContext::Data>(*context.data_) : std::make_shared<ControlContext::Data>();
    ControlContext::Data::Schema schema;
    schema.name = name;
    schema.mask = name == "Border" ? BORDER_MASK : name == "Gauge" ? GAUGE_MASK : SPINNER_MASK;
    schema.factoryKind = ControlFactoryKind::PRIMITIVE_FALLBACK;
    next->primitiveFallbacks[name == "Border" ? 0 : name == "Gauge" ? 1 : 2] = schema;
    context.data_ = std::move(next);
    context.prepared_ = false;

    return {};
  } catch (...) {
    return std::unexpected(exceptionError());
  }
}

std::expected<void, ControlContextError> ControlContextAccess::installScrollSchema(ControlContext &context,
                                                                                   std::string_view name) noexcept {
  if (context.failure_) {
    return std::unexpected(*context.failure_);
  }

  if (name != "ScrollArea" && name != "ScrollBar" && name != "LogView" && name != "DocumentView") {
    return std::unexpected(ControlContextError{Code::UNKNOWN_TYPE, {}});
  }

  if (hasDeclaredType(context, name) || (context.data_ && fallbackFor(*context.data_, name))) {
    return {};
  }

  try {
    auto next =
      context.data_ ? std::make_shared<ControlContext::Data>(*context.data_) : std::make_shared<ControlContext::Data>();
    ControlContext::Data::Schema schema;
    schema.name = name;
    schema.mask = name == "DocumentView" ? DOCUMENT_VIEW_MASK
                  : name == "ScrollArea" ? SCROLL_AREA_MASK
                  : name == "LogView"    ? LOG_VIEW_MASK
                                         : SCROLL_BAR_MASK;
    schema.factoryKind = ControlFactoryKind::SCROLL_FALLBACK;
    next->scrollFallbacks[name == "ScrollArea" ? 0 : name == "LogView" ? 2 : name == "DocumentView" ? 3 : 1] = schema;
    context.data_ = std::move(next);
    context.prepared_ = false;

    return {};
  } catch (...) {
    return std::unexpected(exceptionError());
  }
}

std::expected<void, ControlContextError> ControlContextAccess::installOverlaySchema(ControlContext &context) noexcept {
  if (context.failure_) {
    return std::unexpected(*context.failure_);
  }
  constexpr std::string_view NAME = "Overlay";
  if (hasDeclaredType(context, NAME) || (context.data_ && fallbackFor(*context.data_, NAME))) {
    return {};
  }
  try {
    auto next =
      context.data_ ? std::make_shared<ControlContext::Data>(*context.data_) : std::make_shared<ControlContext::Data>();
    ControlContext::Data::Schema schema;
    schema.name = NAME;
    schema.mask = OVERLAY_MASK;
    schema.factoryKind = ControlFactoryKind::OVERLAY_FALLBACK;
    next->overlayFallback = schema;
    context.data_ = std::move(next);
    context.prepared_ = false;
    return {};
  } catch (...) {
    return std::unexpected(exceptionError());
  }
}

std::expected<void, ControlContextError>
ControlContextAccess::installDataStateSchema(ControlContext &context) noexcept {
  if (context.failure_) {
    return std::unexpected(*context.failure_);
  }

  constexpr std::string_view NAME = "DataStateView";

  if (hasDeclaredType(context, NAME) || (context.data_ && fallbackFor(*context.data_, NAME))) {
    return {};
  }

  try {
    auto next =
      context.data_ ? std::make_shared<ControlContext::Data>(*context.data_) : std::make_shared<ControlContext::Data>();
    ControlContext::Data::Schema schema;

    schema.name = NAME;
    schema.mask = DATA_STATE_MASK;
    schema.factoryKind = ControlFactoryKind::DATA_STATE_FALLBACK;
    next->dataStateFallback = schema;
    context.data_ = std::move(next);
    context.prepared_ = false;

    return {};
  } catch (...) {
    return std::unexpected(exceptionError());
  }
}

std::expected<void, ControlContextError>
ControlContextAccess::installNotificationSchema(ControlContext &context) noexcept {
  if (context.failure_) {
    return std::unexpected(*context.failure_);
  }

  constexpr std::string_view NAME = "Notifications";

  if (hasDeclaredType(context, NAME) || (context.data_ && fallbackFor(*context.data_, NAME))) {
    return {};
  }

  try {
    auto next =
      context.data_ ? std::make_shared<ControlContext::Data>(*context.data_) : std::make_shared<ControlContext::Data>();
    ControlContext::Data::Schema schema;

    schema.name = NAME;
    schema.mask = NOTIFICATION_MASK;
    schema.factoryKind = ControlFactoryKind::NOTIFICATION_BINDING;
    next->notificationFallback = schema;
    context.data_ = std::move(next);
    context.prepared_ = false;

    return {};
  } catch (...) {
    return std::unexpected(exceptionError());
  }
}

std::expected<void, ControlContextError> ControlContextAccess::installThemeCatalogSchema(ControlContext &context,
                                                                                         bool recipient) noexcept {
  if (context.failure_) {
    return std::unexpected(*context.failure_);
  }
  try {
    auto installed = installThemeSelectorSchema(context);
    if (!installed) {
      return installed;
    }
    if (recipient) {
      const auto view = chainFor(*context.data_, "ThemeSelector", context.limits_, {});
      if (!view) {
        return std::unexpected(view.error());
      }
      if (view->factoryKind != ControlFactoryKind::THEME_SELECTOR_BINDING &&
          view->factoryKind != ControlFactoryKind::THEME_CATALOG_BINDING) {
        return std::unexpected(error(Code::INVALID_VALUE, "ThemeSelector"));
      }
    }
    auto next =
      context.data_ ? std::make_shared<ControlContext::Data>(*context.data_) : std::make_shared<ControlContext::Data>();
    if (!hasDeclaredType(context, "ThemeSelectorCatalog") && !fallbackFor(*next, "ThemeSelectorCatalog")) {
      ControlContext::Data::Schema schema;
      schema.name = "ThemeSelectorCatalog";
      schema.mask = THEME_CATALOG_MASK;
      schema.factoryKind = ControlFactoryKind::THEME_CATALOG_BINDING;
      next->catalogFallback.emplace(std::move(schema));
    }
    next->catalogRecipient = next->catalogRecipient || recipient;
    context.data_ = std::move(next);
    context.prepared_ = false;
    return {};
  } catch (...) {
    return std::unexpected(exceptionError());
  }
}

std::expected<void, ControlContextError> ControlContextAccess::themeFamilySchema(ControlContext &context,
                                                                                 std::string_view name,
                                                                                 ControlFactoryKind kind) noexcept {
  try {
    auto next = std::make_shared<ControlContext::Data>(*context.data_);
    auto found = std::ranges::find(next->schemas, name, &ControlContext::Data::Schema::name);
    if (found != next->schemas.end()) {
      found->factoryKind = kind;
    }
    context.data_ = std::move(next);
    context.prepared_ = false;
    return {};
  } catch (...) {
    return std::unexpected(exceptionError());
  }
}

std::expected<void, ControlContextError>
ControlContextAccess::installThemeSelectorSchema(ControlContext &context) noexcept {
  if (context.failure_) {
    return std::unexpected(*context.failure_);
  }

  constexpr std::string_view NAME = "ThemeSelector";

  if (hasDeclaredType(context, NAME) || (context.data_ && fallbackFor(*context.data_, NAME))) {
    return {};
  }

  try {
    auto next =
      context.data_ ? std::make_shared<ControlContext::Data>(*context.data_) : std::make_shared<ControlContext::Data>();
    ControlContext::Data::Schema schema;

    schema.name = NAME;
    schema.mask = THEME_SELECTOR_MASK;
    schema.factoryKind = ControlFactoryKind::THEME_SELECTOR_BINDING;
    next->selectorFallback = schema;
    context.data_ = std::move(next);
    context.prepared_ = false;

    return {};
  } catch (...) {
    return std::unexpected(exceptionError());
  }
}

std::expected<void, ControlContextError> ControlContextAccess::installMessageSchema(ControlContext &context) noexcept {
  if (context.failure_) {
    return std::unexpected(*context.failure_);
  }

  constexpr std::string_view NAME = "MessageBox";

  if (hasDeclaredType(context, NAME) || (context.data_ && fallbackFor(*context.data_, NAME))) {
    return {};
  }

  try {
    auto next =
      context.data_ ? std::make_shared<ControlContext::Data>(*context.data_) : std::make_shared<ControlContext::Data>();
    ControlContext::Data::Schema schema;

    schema.name = NAME;
    schema.mask = MESSAGE_MASK;
    schema.factoryKind = ControlFactoryKind::MESSAGE_BINDING;
    next->messageFallback = schema;
    context.data_ = std::move(next);
    context.prepared_ = false;

    return {};
  } catch (...) {
    return std::unexpected(exceptionError());
  }
}

std::expected<void, ControlContextError> ControlContextAccess::installDialogSchema(ControlContext &context,
                                                                                   std::string_view name) noexcept {
  if (context.failure_) {
    return std::unexpected(*context.failure_);
  }

  if (name != "OverlayHost" && name != "Dialog") {
    return std::unexpected(ControlContextError{Code::UNKNOWN_TYPE, {}});
  }

  if (hasDeclaredType(context, name) || (context.data_ && fallbackFor(*context.data_, name))) {
    return {};
  }

  try {
    auto next =
      context.data_ ? std::make_shared<ControlContext::Data>(*context.data_) : std::make_shared<ControlContext::Data>();
    ControlContext::Data::Schema schema;

    schema.name = name;
    schema.mask = name == "OverlayHost" ? OVERLAY_HOST_MASK : DIALOG_MASK;
    schema.factoryKind = ControlFactoryKind::DIALOG_FALLBACK;
    next->dialogFallbacks[name == "OverlayHost" ? 0 : 1] = schema;
    context.data_ = std::move(next);
    context.prepared_ = false;

    return {};
  } catch (...) {
    return std::unexpected(exceptionError());
  }
}

std::expected<void, ControlContextError> ControlContextAccess::installKeyHelpSchema(ControlContext &context,
                                                                                    std::string_view name) noexcept {
  if (context.failure_) {
    return std::unexpected(*context.failure_);
  }
  if (name != "HelpView" && name != "KeyHints") {
    return std::unexpected(ControlContextError{Code::UNKNOWN_TYPE, {}});
  }
  if (hasDeclaredType(context, name) || (context.data_ && fallbackFor(*context.data_, name))) {
    return {};
  }
  try {
    auto next =
      context.data_ ? std::make_shared<ControlContext::Data>(*context.data_) : std::make_shared<ControlContext::Data>();
    ControlContext::Data::Schema schema;
    schema.name = name;
    schema.mask = name == "HelpView" ? HELP_VIEW_MASK : KEY_HINTS_MASK;
    schema.factoryKind = ControlFactoryKind::KEY_HELP_FALLBACK;
    next->keyHelpFallbacks[name == "HelpView" ? 0 : 1] = std::move(schema);
    context.data_ = std::move(next);
    context.prepared_ = false;
    return {};
  } catch (...) {
    return std::unexpected(exceptionError());
  }
}

std::expected<void, ControlContextError>
ControlContextAccess::installVirtualViewSchema(ControlContext &context, std::string_view name) noexcept {
  if (context.failure_) {
    return std::unexpected(*context.failure_);
  }

  if (name != "VirtualList" && name != "VirtualTable" && name != "Chart") {
    return std::unexpected(ControlContextError{Code::UNKNOWN_TYPE, {}});
  }

  if (hasDeclaredType(context, name) || (context.data_ && fallbackFor(*context.data_, name))) {
    return {};
  }

  try {
    auto next =
      context.data_ ? std::make_shared<ControlContext::Data>(*context.data_) : std::make_shared<ControlContext::Data>();
    ControlContext::Data::Schema schema;

    constexpr std::array MASKS{VIRTUAL_LIST_MASK, VIRTUAL_TABLE_MASK, CHART_MASK};
    const auto slot = name == "VirtualList" ? 0U : name == "VirtualTable" ? 1U : 2U;

    schema.name = name;
    schema.mask = MASKS[slot];
    schema.factoryKind = ControlFactoryKind::VIRTUAL_VIEW_FALLBACK;
    next->virtualViewFallbacks[slot] = std::move(schema);
    context.data_ = std::move(next);
    context.prepared_ = false;

    return {};
  } catch (...) {
    return std::unexpected(exceptionError());
  }
}
} // namespace detail

ControlContext::ControlContext(ControlContextLimits limits) noexcept : limits_(limits) {
  if (!limits.maxDefinitions || !limits.maxInheritance || limits.maxInheritance > MAX_STYLE_BASE_TYPES ||
      !limits.maxStructDepth || !limits.maxMaterializedLeaves) {
    failure_ = ControlContextError{Code::INVALID_LIMIT, {}};
  }
}

ControlContext &ControlContext::registerType(std::string_view name,
                                             std::span<const std::string_view> properties) & noexcept {
  prepared_ = false;
  if (failure_) {
    return *this;
  }

  try {
    if (!identifier(name)) {
      failure_ = error(Code::INVALID_NAME, name);
    } else if (builtin(name)) {
      failure_ = error(Code::BUILTIN_SHADOW, name);
    } else {
      auto next = data_ ? std::make_shared<Data>(*data_) : std::make_shared<Data>();

      if (definition(*next, name) != next->definitions.end() ||
          std::ranges::find(next->schemas, name, &Data::Schema::name) != next->schemas.end()) {
        failure_ = error(Code::DUPLICATE_TYPE, name);
      } else if (next->definitions.size() + next->schemas.size() >= limits_.maxDefinitions) {
        failure_ = error(Code::DEFINITION_LIMIT, name);
      } else {
        Data::Schema schema;
        schema.name = name;

        for (const auto path : properties) {
          const auto index = propertyIndex(path);

          if (index == PROPERTIES.size()) {
            failure_ = error(Code::UNKNOWN_PROPERTY, name, path);
            break;
          }

          if (schema.mask.test(index)) {
            failure_ = error(Code::DUPLICATE_PROPERTY, name, path);
            break;
          }

          schema.mask.set(index);
        }

        if (!failure_) {
          next->schemas.push_back(schema);
          data_ = std::move(next);
        }
      }
    }
  } catch (...) {
    failure_ = exceptionError();
  }

  return *this;
}

ControlContext &ControlContext::define(std::string_view name, std::string_view base,
                                       const ControlSettings &settings) & noexcept {
  prepared_ = false;
  if (failure_) {
    return *this;
  }

  try {
    const auto checked = validateSettings(settings, name, ALL_MASK, false, limits_);

    if (!checked) {
      failure_ = checked.error();

      return *this;
    }

    if (!identifier(name) || !identifier(base)) {
      failure_ = error(Code::INVALID_NAME, !identifier(name) ? name : base);
    } else if (builtin(name)) {
      failure_ = error(Code::BUILTIN_SHADOW, name);
    } else {
      auto next = data_ ? std::make_shared<Data>(*data_) : std::make_shared<Data>();

      if (definition(*next, name) != next->definitions.end() ||
          std::ranges::find(next->schemas, name, &Data::Schema::name) != next->schemas.end()) {
        failure_ = error(Code::DUPLICATE_TYPE, name);
      } else if (next->definitions.size() + next->schemas.size() >= limits_.maxDefinitions) {
        failure_ = error(Code::DEFINITION_LIMIT, name);
      } else {
        Data::Entry entry;
        entry.name = name;
        entry.base = base;
        entry.settings = settings;
        detail::freezeControlDocumentSettings(entry.settings);
        next->definitions.push_back(entry);
        data_ = std::move(next);
      }
    }
  } catch (...) {
    failure_ = exceptionError();
  }

  return *this;
}

ControlContext &ControlContext::defaults(std::string_view type, const ControlSettings &settings) & noexcept {
  prepared_ = false;
  if (failure_) {
    return *this;
  }

  try {
    const auto checked = validateSettings(settings, type, ALL_MASK, false, limits_);

    if (!checked) {
      failure_ = checked.error();

      return *this;
    }

    if (!identifier(type)) {
      failure_ = error(Code::INVALID_NAME, type);
    } else {
      auto next = data_ ? std::make_shared<Data>(*data_) : std::make_shared<Data>();

      if (std::ranges::find(next->defaults, type, &Data::Entry::name) != next->defaults.end()) {
        failure_ = error(Code::DUPLICATE_PROPERTY, type);
      } else if (next->defaults.size() >= BUILTIN_COUNT &&
                 next->defaults.size() - BUILTIN_COUNT >= limits_.maxDefinitions) {
        failure_ = error(Code::DEFINITION_LIMIT, type);
      } else {
        Data::Entry entry;
        entry.name = type;
        entry.settings = settings;
        detail::freezeControlDocumentSettings(entry.settings);
        next->defaults.push_back(entry);
        data_ = std::move(next);
      }
    }
  } catch (...) {
    failure_ = exceptionError();
  }

  return *this;
}

ControlContext &ControlContext::overlayDefaults(std::string_view type, const ControlSettings &settings) & noexcept {
  prepared_ = false;
  if (failure_) {
    return *this;
  }

  try {
    if (!data_ || std::ranges::find(data_->defaults, type, &Data::Entry::name) == data_->defaults.end()) {
      return defaults(type, settings);
    }

    const auto checked = validateSettings(settings, type, ALL_MASK, false, limits_);

    if (!checked) {
      failure_ = checked.error();

      return *this;
    }

    auto next = std::make_shared<Data>(*data_);
    auto &entry = *std::ranges::find(next->defaults, type, &Data::Entry::name);

    if (mergedLeafCount(entry.settings, settings) > limits_.maxMaterializedLeaves) {
      failure_ = error(Code::MATERIALIZED_LEAF_LIMIT, type);

      return *this;
    }

    merge(entry.settings, settings);
    data_ = std::move(next);
  } catch (...) {
    failure_ = exceptionError();
  }

  return *this;
}

std::expected<void, ControlContextError> ControlContext::validate() const noexcept {
  if (failure_) {
    return std::unexpected(*failure_);
  }

  if (prepared_ || !data_) {
    return {};
  }

  try {
    for (const auto &entry : data_->definitions) {
      const auto resolved = resolveData(*data_, entry.name, {}, limits_, entry.settings.origin);

      if (!resolved) {
        return std::unexpected(resolved.error());
      }
    }

    for (const auto &entry : data_->defaults) {
      const auto resolved = resolveData(*data_, entry.name, {}, limits_, entry.settings.origin);

      if (!resolved) {
        return std::unexpected(resolved.error());
      }
    }

    return {};
  } catch (...) {
    return std::unexpected(exceptionError());
  }
}

std::expected<ControlContext, ControlContextError> ControlContext::prepared() const noexcept {
  const auto checked = validate();
  if (!checked) {
    return std::unexpected(checked.error());
  }
  auto result = *this;
  result.prepared_ = true;
  return result;
}

bool ControlContext::empty() const noexcept {
  const ControlContextLimits defaults;
  return !data_ && !failure_ && limits_.maxDefinitions == defaults.maxDefinitions &&
         limits_.maxInheritance == defaults.maxInheritance && limits_.maxStructDepth == defaults.maxStructDepth &&
         limits_.maxMaterializedLeaves == defaults.maxMaterializedLeaves;
}

bool ControlContext::hasRegisteredType(std::string_view name) const noexcept {
  return data_ && std::ranges::find(data_->schemas, name, &Data::Schema::name) != data_->schemas.end();
}

bool ControlContext::matchesRegisteredType(std::string_view name,
                                           std::span<const std::string_view> properties) const noexcept {
  if (!data_) {
    return false;
  }
  const auto found = std::ranges::find(data_->schemas, name, &Data::Schema::name);
  if (found == data_->schemas.end()) {
    return false;
  }
  Mask mask{};
  for (const auto path : properties) {
    auto index = propertyIndex(path);
    if (path == "mode" && found->mask.test(271)) {
      index = 271;
    }
    if (index == PROPERTIES.size() || mask.test(index)) {
      return false;
    }
    mask.set(index);
  }
  return found->mask == mask;
}

std::expected<ResolvedControl, ControlContextError>
ControlContext::resolve(std::string_view name, const ControlSettings &instance) const noexcept {
  const auto checked = validate();

  if (!checked) {
    return std::unexpected(checked.error());
  }

  try {
    if (!identifier(name)) {
      return std::unexpected(error(Code::INVALID_NAME, name));
    }

    if (data_) {
      return resolveData(*data_, name, instance, limits_);
    }

    const Data empty;

    return resolveData(empty, name, instance, limits_);
  } catch (...) {
    return std::unexpected(exceptionError());
  }
}

ControlContextLimits ControlContext::limits() const noexcept {
  return limits_;
}
} // namespace portals::ui
