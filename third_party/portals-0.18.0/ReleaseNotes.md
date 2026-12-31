# Release notes

Versions are listed newest first. Entries describe implemented changes;
planned work is not included. An **Unreleased** heading has no publication date.

## Unreleased

## v0.18.0 (2026-12-31)

### Added

- Twelve opt-in Gauge fill ramps with prepared Unicode cells and whole-ramp ASCII fallback for incompatible terminal widths. Existing solid fill remains the default.
- Thirty-four owning activity-spinner sequences, with exact frame intervals and per-frame holds. Adjacent repeated frames are compressed without raising the default frame budget; pause, reduced motion and hidden-widget scheduling remain supported.
- Explicitly prepared numeric heat maps, labeled horizontal signed bars and scalar progress rings. Visible-only preparation, finite budgets and transactional failure preserve bounded work; painting retains no source spans and performs no presentation allocation.
- A themed `ui::chartSurface` recipe and native loading/value-chart galleries, with English/Russian guides and recorded-speed terminal examples in light and dark themes.

### Compatibility

- Existing Spinner presets, Gauge solid fill and model-backed Chart modes remain available. Public option and widget layouts have grown: rebuild consumers and use headers/libraries from the same SDK.
- Activity frame data includes its MIT permission notice in source, installed SDKs and browser bundles. No JavaScript runtime is added to native controls.

## v0.17.0 (2026-12-31)

### Added

- Opt-in clockwise perimeter progress on existing frames: determinate work, an indeterminate moving segment, success, failure and cancellation preserve frame glyphs, captions and child content.
- Reusable native C++ progress snapshots and configurable one-cell animation helpers. Cadence follows path length and explicit rate limits; delayed callbacks slow motion instead of skipping cells. Animation uses the application's scheduler, without a JavaScript runtime or widget-owned threads.
- A perimeter-progress example with dark/light themes, pause, resize and headless preparation checks, accompanied by real-time terminal captures.

### Compatibility

- Existing frame calls keep progress disabled by default. FrameOptions has additional presentation fields; rebuild installed consumers and use headers and libraries from the same SDK.

## v0.16.0 (2026-12-28)

### Added

- Opt-in native dialog titles in the frame, including rounded borders, bracket decoration and alignment. Existing heading-row presentation remains the default; installed consumers must rebuild for the extended options layout.

## v0.15.0 (2026-12-27)

### Added

- Optional native Russian and US English word hyphenation for mixed-document WORD paragraphs. Bounded, resumable matching preserves canonical UTF-8 offsets and keeps existing wrapping when disabled or unsupported.
- Reproducible pinned pattern data, original sources and license notices in installed SDKs and offline documentation.

## v0.14.2 (2026-12-26)

### Fixed

- Nested declarative mounts release control and frame preparation temporaries before
  mounting children, preventing Windows Debug stack exhaustion while preserving
  transaction rollback and deferred reference publication.

## v0.14.1 (2026-12-24)

### Fixed

- Windows VT input keeps a single observation time for records already queued in the same bounded batch. Processing pauses no longer turn a queued mouse-release report into an Escape that can close a newly opened dialog. Standalone Escape timeouts and input work limits remain unchanged.

## v0.14.0 (2026-12-24)

### Added

- Bundled Sans and Mono fonts alongside Serif in the optional drawing component.
  Callers can choose an immutable font without external font files.
- Pinned font provenance, integrity checks and packaged license notices for all
  three faces. Existing Serif defaults and font ownership contracts are preserved.

## v0.13.0 (2026-12-23)

### Added

- Opt-in source RGB color keys for SIXEL commands and mixed-document image blocks.
  Keyed pixels reveal existing terminal cells before palette conversion, avoiding
  integer-percent background tint. Other images retain their opaque defaults.

### Rendering contract

- Keyed images require conservative cell cleanup before replacement. Changing
  only the color key invalidates retained image output and removes old pixels.
- Keyed clips retain rectangular occlusion: transparent pixels expose terminal
  cells, not lower images. This is knockout behavior, not alpha compositing.

### Compatibility

- Existing Canvas calls and default opaque output remain source-compatible.
  Rebuild the static SDK and consumers together for the added image metadata.

## v0.12.0 (2026-12-22)

### Added

- Optional `portals::drawing` component for bounded native drawing, measured
  text, embedded serif glyphs and raster output. Published native SDKs include
  the component, relocatable CMake exports and the required font/vendor notices.
  Source builds keep the component disabled unless explicitly requested.

### Fixed

- Preserve selected theme colors in a stable SIXEL palette.
- Resume mixed-document table word wrapping after a full cell row and preserve
  table after-spacing in projected fragments.
- Allow text/image anchor remapping only with source-backed position evidence.

### Release validation

- Seal and verify the same qualified Release libraries before packaging,
  including the drawing archive and its install/export metadata.
- Verify the drawing component from a separate relocated SDK consumer.

### Compatibility

- Rebuild the static SDK and consumers together. Existing source defaults and
  the `portals::core` target remain available; drawing is an optional component.

## v0.11.0 (2026-12-21)

### Added

- Structured mixed-document tables with bounded cell wrapping, column alignment
  and source-fragment projection. Nested quotations, list markers and code
  continuations retain their structure without changing searchable source text.
- Markdown source highlighting composes supported fenced-language profiles with
  the shared bounded code-syntax engine. Unknown languages retain plain bodies.
- A configurable mixed-document focus marker, including a paint-only managed
  setter. The marker remains enabled by default for existing Portals consumers.
- Expanded text-annotation tests, an example and English/Russian integration
  guides; SIXEL decimal, repeat and raster boundary regression coverage.

### Development

- Small standalone test changes select related native checks instead of all
  examples, SDK consumers and whole-project naming. Uncertain changes retain
  the full qualification path.
- Native fixture preparation limits concurrent writers and avoids redundant
  large-directory data. MSVC Debug qualification retains the reviewed consumer
  debug-information policy.

### Compatibility

- Rebuild the static SDK and consumers together after the appended structured
  paragraph and mixed-document configuration fields. Existing source defaults
  and the `portals::core` target remain available.

## v0.10.0 (2026-12-16)

### Added

- Shared language metadata and worker-owned syntax artifacts for bounded source
  viewing and embedded code consumers, including D and F#. The runtime corpus
  covers 100 distinct language examples with and without a final line break.
- Optional viewer code profiles with immediate local previews and background
  source-qualified refinement. Original encoded byte coordinates are preserved;
  source text and source-sized style vectors are not materialized in RAM.
  Scratch storage has an explicit disk quota and capacity failures remain typed.
- Independent read-session capability for providers that can read through separate
  handles. Default providers retain serialized access.
- Background work classes preserve interactive worker capacity beside long source
  jobs; executors without that capability retain finite previews.

### Fixed

- Finite SQL previews reuse the same bounded dialect tokenizer as complete SQL
  artifacts, including MySQL executable comments.
- Pinned Asymptote, MetaPost, Magik and PowerBASIC lexical cases, and Standard ML
  and Gui4Cli end-of-file styling. Gui4Cli commands following line comments are
  recognized again.

### Compatibility

- Rebuild the static SDK and consumers together after appended decoder,
  source-capability, viewer-configuration and status fields.
- Emscripten scratch-backed syntax operations report UNSUPPORTED rather than
  retaining source-sized artifacts in the default in-memory filesystem.

## v0.9.0 (2026-12-15)

### Added

- DocumentView supports bounded one- or two-column text flow, accepted-frame
  column geometry, ordered row/page navigation and a narrow-window fallback.
  Optional decoded-NUL rejection preserves the default decoding and raw HEX
  behavior. Rebuild the library and consumers together after the appended
  configuration and status fields.

- MixedDocumentView supports one or two flowing text columns with a configurable
  gap, a narrow-window fallback, and accepted-frame column geometry for consumers.
  Paging, links and illustrations share the same bounded document pipeline.

- MenuBar presents shared actions in a horizontal row with nested popup menus,
  explicit keyboard activation, pointer switching and accessible narrow-window
  overflow. Declarative and loaded scenes share the same Ref and action graph.
  Complete runnable examples include two themes. Update the library and consumers
  together; the standalone PopupMenu behavior remains available.

### Fixed

- Keep naming checks limited to affected sources when C++ changes include release
  notes or Markdown documentation; retain dependency and unknown-input safeguards.

## v0.8.1 (2026-12-13)

- Restore recognizable button contours in the file chooser while keeping its
  surfaces flat; separate paging and selection actions to avoid clipping in
  narrow terminals.

## v0.8.0 (2026-12-12)

### Added

- `TextArea` adds finite UTF-8 multiline editing over the existing text history,
  with independent views, shared Undo, raw newline preservation, clipboard
  qualification and checked source snapshots. Loaded settings and a complete
  two-theme example are included. Built-in themes keep its text surface readable
  while focus accents the frame and caret. New document/history/managed-error
  fields require a coherent library and consumer rebuild. Syntax backend
  integration remains separate from the shared annotation design contract.

- `MaskedInput` adds required digit, Unicode-letter and visible-grapheme slots,
  escaped literals and checked owning mask errors. Automatic separators use
  the existing LineEdit draft and history; incomplete input remains editable.
  Supplied editor recipes can share FormField validation. The complete shipment
  example includes shared accepted text and live dark/light theme selection.
  Editor result/settings and managed-error layouts changed; rebuild the SDK
  and its consumers together.

- Add `ThemeSelectorRef::requestOpen()` for callback-driven opening after layout changes, with cancellable admission and exact deferred diagnostics. The synchronous `open()` contract is preserved.

- `EditableDocument` adds local UTF-8 edits over read-only byte providers, including
  sources with an unknown total size. Bounded Unicode preparation and exact-version
  publication support multi-range replacements, shared Undo/Redo and reading anchors
  without copying the complete baseline. A shared `SourceBudget` accounts for retained
  implementation storage. Save tickets track logical acknowledgements; the application
  owns physical export. The complete two-view workbench demonstrates file/custom
  sources, retained histories, detected conflicts and explicit baseline recovery.

- Chart adds bars, OHLC ticks, adjustable column width and Unicode/ASCII/custom
  glyph profiles. Optional subcell rendering uses half-row candles/bars and
  Braille lines. Model projections support moving-average overlays and per-row
  colors; preparation owns the visible output and obeys a configurable cell budget.
  Complete price/volume/RSI and style examples are documented in both themes.
  Default whole-cell behavior remains available. Public Chart type layouts changed:
  rebuild the SDK and its consumers together; this is not a binary-compatible update.

- Controls can opt into shadows independently of frames through scoped `ui::shadow`
  stages, typed declarations or runtime PSS. Overlay shadows preserve underlying
  text while tinting known colors; solid shadows use a configurable background.
  Offsets, opacity and colors are configurable. Ancestor content clips, pointer
  geometry and popup cascade paint order remain explicit. Native frame owners
  must support the owning `ShadowCommand` alternative and decoration clip; native
  consumers need rebuilding after the new paint hook.
- Mixed scenes capture owning text, fills and RGB image placements, resolve opaque
  clipping and overlap, and prepare bounded visible tiles. The opt-in scene writer
  combines cell and graphics damage in one retryable transaction, with shared
  preparation quotas and explicit terminal qualification. Application can use a
  supplied renderer and graphics geometry; the default cell-only path remains.
  The optional SIXEL provider connects this path to native terminal output;
  FrameStream and Canvas-view provide source delivery on top of this output path.

- Optional `portals::sixel` encodes bounded RGB332 image payloads for mixed scenes.
  Native graphics startup queries support and graphics-cell geometry through the
  existing input owner, preserves unrelated input, and owns/restores DECSDM for
  screen-origin output without scrolling partial bottom bands. An illustrated
  page example targets Windows Terminal on Windows and WSL. Graphics snapshots
  require reopening after resize or zoom.

- FrameStream adds bounded immutable frame delivery with one waiting latest image,
  first-wins source closure and separate presentation outcomes. Application can
  attach a ready Canvas-view, prepare owning scenes on its background executor,
  retain cancelling work until worker exit and acknowledge the final source
  sequence after writer flush. A generated-source example shows a 60 FPS source
  with output capped at 25 FPS.

- SpinBox adds standard, compact and arrow button skins through the fluent API and
  loaded scenes. The existing editor and step-button classes remain independently
  stylable; both buttons also share the `spin-box-button` class. The complete
  order-settings example demonstrates all skins, availability states and two themes.

- Slider recipes add named ASCII, line, rounded and block skins and owning custom
  track/fill/thumb glyphs, with equivalent loaded-scene settings. Independent PSS
  paint leaves style each part through the existing atomic cascade. Token-based
  themes show focus on the thumb and muted read-only/disabled states. The complete
  settings guide demonstrates all skins, customization, previews, Reset and themes.
  The default ASCII glyphs and numeric/input operations remain compatible.

- Spinner adds ARC, CIRCLE, SQUARE, TRIANGLE, ARROW, BLOCKS, ELLIPSIS and PULSE
  presets. Recipes accept compact preset names and owning frame lists, while
  existing enum, options and LF-separated frame forms remain available. The
  loading-indicator guide demonstrates every preset and a custom animation.
  BRAILLE now follows eight visible dot positions without an empty frame.
  Its expanded Unicode cycle needs maxFrames >= 8; the default of 64 is unchanged.
  Unicode presets use a complete ASCII sequence when the receiving width policy
  cannot display their glyphs in one cell; custom frames remain checked.
  Managed and declarative spinners now register their natural PSS type; explicit
  style type overrides remain supported.

- Virtual-row recipes can opt into natural composed record heights with
  `.autoRowHeight()`. Measurement, mounted rows and source history remain bounded;
  tall records support cell-level reading offsets, and finite sources retain a
  full final page when content permits. Fixed-height defaults are preserved.
  A complete task-card guide demonstrates different compositions, source switching
  and existing row-editing controls. Portable checkpoints retain their existing
  format; the additional within-record cell offset is kept in view-local memory.

- Opt-in declarative virtual rows compose ordinary checkboxes, labels, editors and
  buttons for visible model records. Fields and callbacks retain exact record
  identity; row-owned bindings and activity are released on retirement. Finite
  models and bounded background window providers share the composition API without
  inventing totals for streaming sources. One unfinished edit can retain its row;
  completed editor history lasts while the editor remains mounted. Source switching
  remembers supported reading positions. Fixed row height and source capabilities
  qualify layout, navigation and editing. Rebuild consumers with matching headers
  and library for the changed managed-scene and edit-state layouts.

- Optional bounded navigation checkpoints preserve location roles through explicit
  provider codecs and portable resource keys. Versioned envelopes validate structure
  and accidental corruption before restore; imported positions do not grant write
  authority. Application-owned storage remains optional and synchronous, with no
  implicit filesystem or UI-thread I/O.

### Changed

- The common file and directory chooser adds a Places sidebar and Name/Type
  columns on wide terminals, with the same destinations in a compact toolbar.
  Editable Name/Folder candidates, Ctrl+L location focus, grouped primary actions,
  adaptive list height and page actions hidden for single-page lists simplify
  navigation; checkpoints retain candidate drafts and native path identity.

- SpinBox now uses visible `[ - ]` and `[ + ]` button contours by default. Its
  intrinsic width grows from 10 to 18 cells; `.skin("compact")` retains the former
  one-cell step buttons. The three-child structure, editor focus stop and numeric
  editing/validation/model behavior remain unchanged. Arrow glyphs use ASCII
  fallbacks when the receiving width policy cannot display them in one cell.

- Virtual rows now provide one outer Tab stop and separate row-navigation and
  control-editing modes. Up/Down move the current row instead of only shifting
  the reading window; Enter/F2 enters row controls and Escape returns after
  checked editing admission. Finite views expose a styled scrollbar and current
  marker; read-only position bindings distinguish exact indices from unknown
  source extents. Updated examples bound their width and identify the accepted
  active source separately from keyboard focus.

- Model-workspace guides connect shared selection, accepted values, per-record drafts,
  source switching and reading-place recovery. The city example includes a list,
  table and form; a read-only domain snapshot demonstrates a non-file LogView.
  The reversed-navigation example uses cold descriptors for ordinary bindings and
  retains one explicit checked projection binding.

- Text bookmarks follow edits with insertion affinity and Unicode grapheme-boundary
  qualification. An optional finite document session retains selection, Undo/Redo,
  logical identity and savepoints independently of its views and physical save target.
  Save acknowledgements preserve newer dirty edits; external replacement requires
  explicit conflict resolution. `ui_text_document.hpp` provides checked commands
  and read-only label bindings, with 4096-byte/grapheme UI defaults. The metadata-only
  change map does not require loading a provider's complete text. Windowed editing
  and file I/O remain provider/application responsibilities. Content-state history
  tracking is opt-in; rebuild consumers for the changed TextHistoryOptions layout.

- Declarative current-record forms map typed fields to the existing FormField/LineEdit
  controls, with required/typed validation, readonly fields and live localized captions.
  Ordinary child recipes can add a Save/Cancel row directly. The optional
  `ui_model_form.hpp` header provides bounded string and numeric defaults, explicit
  owning codecs and custom editor factories. Large/windowed text requires an explicit
  capability-aware editor/source. Invalid typed drafts retain their exact-target text
  and history; `draftText(target)` provides explicit owning recovery after deletion.
  Save retains per-field pending/partial results and adds no multi-field atomicity.
  FormFieldConfig has changed layout; rebuild consumers with matching headers and library.

- Current-record edit sessions retain drafts and editor history by exact record and
  field. They reuse the existing editing modes and distinguish pending submission
  from source acceptance. A complete declarative city-directory guide demonstrates
  navigation, explicit save and cancel; source capabilities qualify conditional
  writes and partial results.

- Owned sequence models support checked `update(RowId, value)` and collected
  `row(RowId, value)`. Replacement keeps the row identity and navigation position;
  equal comparable values are silent. `navigation.currentRow()` reads the existing
  current identity without registering another binding. Value-only revisions preserve structural
  history retention. The list/table guide includes a complete itinerary example.

- Scalar values use cold `ui::model` declarations with typed `.value()` and `.field(...)`
  access. Labels, buttons and ordinary Border titles share value projections, live
  formatting and checked source replacement. Compatible projected bindings retain
  their projection; computed captions replace their complete expression. Optional
  bindings own their observation state without adding storage to unbound controls.
  Localized live expressions accept explicit resource resolvers and language
  dependencies. Native ScrollArea-owned frame titles remain static.

- `navigation.current()` is available as a read-only scalar source. The owning
  `ui::bySource` projection maps its accepted resource to bounded domain metadata
  without reading rows or registering unselected sources. The model-switching guide
  now derives its region caption from accepted navigation instead of assigning a
  separate caption after a switch. Use matching headers and library when rebuilding
  consumers; managed caption binding payloads have changed internally.

- End preparation for long wrapped text reuses one bounded working state across
  capped background quanta and skips printable ASCII rows that cannot remain
  visible. `DocumentViewConfig.workBytes` now describes one preparation quantum;
  `tailWorkTurns` defaults to 32 per managed seekable text-tail job, with 1 keeping
  the previous single-quantum granularity. An 8 ms soft slice is checked between
  quanta; provider calls can exceed it. Retained-memory limits and per-page
  cancellation/revision checks remain in place. The new setting is also accepted
  in loaded scenes. DocumentViewConfig and ControlDocumentSettings have changed
  binary layouts; rebuild consumers with the library. File-backed text-tail jobs
  reuse a worker-local native handle, validate each page against its captured
  generation/extent, and validate the path before publishing any continuation or
  frame. Optional provisional read sessions reserve 4 KiB only while active;
  `ByteDocumentProvider` has an appended virtual operation, so adapters must also
  be rebuilt. Ordinary reads and gzip source semantics are unchanged.

- Native document qualification tools exercise one or four visible viewers on
  generated SQL/Markdown and gzip sources, verify sampled text and exact colors,
  and report process memory separately from shared source credits. Small CLI
  regressions run with tests; multi-gigabyte workloads are explicit. The
  [measured profile](docs/document-qualification.md) records reproducible results
  and the limits of provisional syntax and compressed seeking.

- FindBar can search the current DocumentView or file-backed LogView source on
  workers without loading the document or retaining every match. Next/Previous
  cover the complete source, with exact original-byte ranges and optional match
  styles in text and hexadecimal projections. Source replacement keeps the query
  and reading position while cancelling obsolete results. A complete declarative
  example combines search, navigation, source colors and background export.

- Document sources support bounded raw-byte copies and streaming export to a
  host sink or an exclusively created output file. Existing files are preserved;
  failures and cancellation report partial progress. Viewer export captures its
  source at admission and delivers completion through the existing UI runtime.
  Managed errors can retain precise document/decoder details. The diagnostic
  layout changes; rebuild consumers with the library.

- An optional gzip source lets DocumentView navigate decompressed text through
  bounded buffers and in-memory restart checkpoints. Enable `PORTALS_ENABLE_GZIP`
  and link `portals::gzip`; the normal core build has no compression dependency.
  Cold seeks may require cancellable replay, and the logical size remains unknown
  until validated EOF. Concatenated members are supported; corruption is reported
  as a source error. A complete example switches between plain and compressed SQL.
  ByteDocumentProvider adds optional worker-side extent discovery and default
  nonblocking cache/pinned-budget hooks, and
  DocumentError carries nested retry-budget overlap. Rebuild custom providers
  and consumers together with the library.

- Text rendering can borrow a selected grapheme range without copying a whole
  row for each syntax span. TextCommand and RenderCommand have a changed binary
  layout; rebuild consumers together with the library.

- DocumentView adds worker-prepared SQL/MySQL and Markdown source highlighting,
  compact language selection in descriptions, references and loaded scenes, and
  theme-controlled semantic roles. The default AUTO policy provides provisional
  local colors and bounds automatic refinement; long exact context computation is
  explicit. A position marker identifies provisional colors, and status reports
  their accuracy independently of refinement errors. Syntax caches are optional
  and bounded; forward-only sources retain accepted bytes within explicit history
  limits. DocumentViewConfig and DocumentViewStatus have changed binary layouts;
  rebuild consumers together with the library.

- A new document example opens a path from a field or the command line, switches
  between text and hexadecimal modes, and provides help without opening a terminal.
  Native Unicode and extended Windows paths use the example's process manifest.
  DocumentView shows recoverable source read errors inside its frame; the caption
  keeps bounded, optional storage and preserves the original typed diagnostic.

- DocumentView End prepares long wrapped ASCII spans faster and continues bounded
  intermediate work without waiting for another layout or paint. The final page,
  Unicode boundaries, cancellation and shared memory limits are preserved; very
  long logical lines can still require substantial cumulative reading.

- DocumentView can inspect raw bytes in hexadecimal form with grouped byte cells,
  a safe character column and independently styled byte classes. Text/hex mode
  changes preserve the requested byte position; successful changes supersede
  unresolved navigation in the previous representation. Row width, grouping,
  auto-fit and mode can also be configured in loaded scenes.

- DocumentView supports compact row/page/Home/End commands from references and
  opt-in fast scrolling, shared with keyboard and mouse navigation. Paging uses
  the current arranged content height, including immediately after resizing;
  queued page movements retain their accepted row distance. Fast-step and overlap
  settings also work in loaded scenes, with collected or checked command errors.

- DocumentView End and dragging to EOF find a bounded final page from the tail
  of seekable sources with a known exact extent, avoiding a mandatory full-file
  scan. Distant logical line numbers remain unknown; very long lines can still
  require substantial background scanning. Existing raw-byte seeks are unchanged.

- DocumentView footer percentage estimates coverage of original source bytes
  through the lower edge of visible content. It reaches 100% only when the final
  source byte is visible; decoder read-ahead and decoded UTF-8 size do not count.
  Unknown extent stays unknown until final visible EOF, and a clipped unwrapped
  line does not report 100% before its final byte appears.

- DocumentView moves one displayed row per normalized wheel step by default; a
  terminal line feed does not add an extra empty display row, while real blank
  rows remain. End requests the last full page. The scrollbar is a separate
  approximate window-position projection over the known byte extent, accounting
  for the visible span. Dragging to its maximum endpoint requests the last full
  page like End; background scanning retains a bounded row window. Explicit
  `seekByte(offset)` keeps its raw-byte anchor and bounded local seek behavior.

- Clarify the separate MIT attribution of adapted Textual palette values, retain
  their complete notice in the browser gallery bundle, and document the existing
  Linux-only Monocypher dependency and its offline license notice.

- Split installed-consumer compilation into dependent fixture phases while preserving
  default-build targets, excluded negative probes and runtime coverage. Each phase
  keeps the existing timeout; Ninja checks that the final full build adds no work.
  The relocated test consumer also avoids redundant links caused by linker
  dependency metadata on paths with spaces, without changing ordinary SDK builds.
- Add the optional `ModelSnapshot::positionHistory()` virtual capability for bounded
  ordering proofs. Existing provider sources need no override, but the virtual interface
  changes: rebuild provider binaries and SDK consumers against matching installed headers
  and library. Compatibility with an older binary SDK/provider vtable is not promised.

- Refresh earlier prepared list/table navigation bindings on the next ordinary
  frame when a later view changes their shared position. Synchronization no longer
  requires another input, and settled bindings do not keep redrawing.

- Reduce GCC installed-package CI consumer debug-information cost while retaining
  Debug assertions, standalone-header checks and runtime coverage. The opt-in is
  disabled for ordinary builds; failed native CI jobs retain compiler commands and
  completed Ninja action timings for diagnosis.

- Separate installed-package preparation and runtime verification into dependent
  CTest fixture phases, preserving complete consumer/header coverage and individual
  test limits. Package commands now report phase timestamps and elapsed time.
- Mounted managed lists and tables remember current, selected and reading positions
  separately for each model. Shared navigation contexts admit a whole model change
  before replacing any participant; failed admission preserves the old group. Explicit
  RESET abandons saved position. Pending/incompatible identity stays visible instead
  of silently selecting row zero, while unversioned models retain ordinary local use.
  Model-owned preparation follows the destination; callback-only changes preserve
  navigation and outstanding requests. History metadata has bounded memory admission.

- LogView source switching remembers paused reading positions and following mode
  for bookmark-capable sources. File restoration checks native identity and a
  bounded record witness on the worker; incompatible or unavailable history is
  reported without silently jumping to the tail. Checkpoint metadata is bounded
  independently of source length; custom cursor providers can opt in.

- Clarify control selection and data-state examples in the English/Russian guides;
  group scrollbar arrows with the scrollbar and show the existing Spinner
  animation directly on its guide page.

- RadioGroup arrows and Home/End now move the active option without publishing
  selection. Space/Enter confirms; blur does not. Use `.immediate()` or
  `RadioSelectionMode::IMMEDIATE` to retain selection while navigating, with the
  same policy in scene resources. Read-only groups remain focusable and navigable.
- RadioGroup paints selected markers independently from active captions. Built-in
  light/dark themes use muted read-only text without italic or underline, preserve
  keyboard focus styling, and keep selected markers on the surface background.
  The sparse `:read-only` qualifier composes with `:focused` or `:selected`. Rebuild SDK
  consumers for the selector qualifier API and widget virtual hook.

### Fixed

- Text-property mutations and resource concatenation retain their inputs when a
  synchronous callback destroys the original observing proxy or operands. Exact
  errors, shared mutable resolvers and outer-operation result ordering are retained.
  The text-proxy layout changed; rebuild the SDK and its consumers together.

- Popup menus keep their root anchored when taller submenus open, align child
  content with the selected parent row while viewport space permits, and continue
  a cascade away from its ancestors after flipping at the right edge. The complete
  popup plane still respects its configured size cap. The document-desk guide
  includes three-level menus, lower-edge placement, resizing and both color themes.

- Keep the final DocumentView page full on repeated End and EOF drags with
  long unwrapped lines or a late bookmark seed. Tail checkpoint reuse now
  requires a proven full row window; preparation retains bounded memory.

- Keep the held DocumentView scrollbar stable while background windows arrive.
  A gesture uses one byte-position scale; an unchanged pointer no longer
  schedules another seek, and moving down does not jump backward when visible
  rows have different byte lengths.

- Accumulate rapid DocumentView wheel/key navigation while background work is
  running instead of repeating a target from the old frame. Keep accepted motion
  across temporary provider waits, resize and long backward movement; discard
  impossible motion at proven boundaries before reversing direction.

- Keep the focused LogView text surface in its normal theme colors; its frame
  and scrollbar carry the focus accent. Refresh the model-switching recording.

### Added

- Toggle DocumentView line numbers while reading through compact Ref commands.
  Reflow preserves the reading anchor and queued input; assigning the existing
  setting again does not schedule redundant work.

- Add opt-in semantic paint roles to runtime PSS and layered styles. DocumentView
  exposes separate body, line-number gutter and position styles; palette changes
  repaint prepared data without re-reading documents. Role declarations are
  runtime-only; existing compile-time styles remain supported.

- Add a read-only DocumentView with background text windows, original-byte navigation,
  optional line numbers, encoding selection and source switching. Native declarative
  and resource recipes share frame, size and scrollbar settings.

- Add a bounded streaming document decoder for UTF-8, UTF-16LE/BE, UTF-32LE/BE,
  Windows-1251 and Windows-1252, with source byte spans and opaque checkpoints.
  Escape mode is not yet supported; callers must bind checkpoints to source revisions.

- Add worker-only byte document sources backed by files, immutable memory or custom
  providers. Shared-budget page leases and resumable sparse line indexes keep resident
  storage bounded without limiting logical line length or requiring a known extent.
  File reads reuse the existing backend; pages and index lookups validate source revisions.
- Declare small owned arrays or immutable providers with cold `ui::Model`, and bind
  projected lists/tables through an explicit `ui::Navigation` when positions should be
  shared. Model-only views remain independent; checked/collected model switching uses
  the existing managed runtime. Prebuilt table columns and named configs retain per-view
  preparation overrides and support Ref-first construction.

- Edit copyable owned sequences with checked insert/erase/move/clear and SDK-assigned
  stable identities. Default capacity is 4096 rows; the rolling proof window retains
  1024 changes. Edits continue beyond that window, live identities remain exact, and
  older missing identities report UNAVAILABLE without discarding saved checkpoints.
  Large providers retain their existing payload and publication ownership without
  registration-time row reads or copies.

- Add scene-owned shared navigation contexts for managed lists and tables, with
  independent current, selected-set and optional reading-anchor channels. Stable
  row identities synchronize views without copying screen offsets; weak handles
  and qualified replies preserve scene lifetime and reject stale results.

- Provider-level model bookmarks with resource identity, qualified resolution
  replies, and bounded finite-snapshot change maps. Stable row identity survives
  reordering; declared removals resolve a neighboring row without scanning the
  model. This foundation does not yet restore control viewports automatically.

- Switch a mounted LogView between file, finite-model and generic provider
  sources with `Ref<LogView>::model`, or inspect admission errors explicitly
  with `setModel`. Rebinding preserves control identity and styles, resets
  navigation, and prevents cancelled work from installing stale results.

- Add file-backed LogView through `ui::logFile` with deferred worker I/O,
  bounded prepared windows, tail following and native navigation. The rich file
  model supports byte reads and resumable literal search without retaining the
  whole file or a dense row index. Finite snapshot bindings retain positional
  access through an opt-in text adapter. Rolling in-memory logs remain supported.

- Add an opt-in bounded window-source API for asynchronous providers without a
  required total row count, shared page/work budgets, owning pins, and explicit
  continuation/readiness states. The finite snapshot adapter is read-only;
  existing model and control bindings retain their current capabilities.

- Add per-control English/Russian styling references, a gallery styling index,
  and a complete Button guide. Document supported paint roles, defaults,
  configuration-only settings and limitations, including all scrollbar PSS parts.

- Add an English/Russian widget gallery with static previews and links to control
  guides, available in the ordinary HTML documentation without the experimental
  WebAssembly gallery.

- Add numeric SpinBox editors with a shared validated numeric source, ordinary
  LineEdit history, decimal drafts and step buttons. Immediate, completion and
  explicit publication preserve invalid drafts, accepted spelling and external
  revision conflicts. Numeric references distinguish accepted drafts from commits;
  typed resources and a complete numeric form use the same settings.

- Add horizontal numeric sliders with validated finite sources, live user changes,
  gesture completion, keyboard/mouse input and checked numeric references.
  Scene resources share range, increment, read-only and sizing settings; external
  numeric sources reject competing initial values and retain newer writes during drag.
- Add passive plain-text tooltips to ordinary recipes and loaded scene properties.
  Focus and hover share a configurable delay; automatic host ownership, Unicode
  wrapping, clipping and cancellation reuse the existing scene and overlay lifecycle.


- Add boolean `Switch` and `ui::toggle` with model-backed input, read-only policy,
  configurable equal-width ASCII decorations and observing `checked()` properties.
  Programmatic assignment collects typed failures and preserves exact receipts;
  user-only change callbacks, scene resources and theme/sizing use existing controls.

- Add a resident `RadioGroup` with a coherent immutable single-selection model,
  stable row identities, compact scene-owned label/model recipes and unified Ref.
  Keyboard/mouse selection, disabled/hidden options, read-only input, themed
  clipped painting and code-bound scene-resource factories share the existing
  state, error and cleanup contracts. Include a complete device settings example
  and English/Russian guide.

- Add action-backed popup menus with owned submenus and explicit Unicode mnemonics.
  Ordinary scene composition supplies the overlay host; the unified popup reference
  supports checked open/dismiss. Leaf activation closes the popup and restores focus
  before invoking the shared action. Loaded scalar presentation keeps action bindings
  in code. Include a complete public example and installed-consumer coverage.

- Add `StatusBar` and `ui::statusBar(...)` for horizontal status sections with
  themed full-width backgrounds, disabled appearance and ordinary Row sizing.
  Labels and key hints retain their existing references and input behavior.
  A complete example shows dynamic status, key help and resizing.

- Add a complete resizable work-queue example with a command menu, editor,
  virtual table, shared Save action and bottom controls. The complete program
  is also compiled against the installed package.

- Add invisible `ui::spacer(weight)` and `ui::spacing(cells)` layout items for
  direct `HBox` and `VBox` children. Flexible space uses weighted allocation;
  fixed gaps retain their extent when clipped. Add a complete resizable profile
  form example with bottom-aligned actions.

- Set exact, automatic, content-preferred and weighted flex sizes through runtime
  PSS, with independent hard bounds on both axes. Loaded scenes and typed
  attributes support the corresponding fit/min/max and per-axis flex settings.
  Conflicting settings are rejected before publication or control construction.
  Existing C++ sizing methods and compile-time `min-width` remain unchanged;
  the new PSS sizing declarations are runtime-only.
  Sizing-only rules retain their owning payload when copied or replaced in
  style layers. Complete C++ and scene/PSS profile-form examples demonstrate
  bounded fields, saved values and caption-driven button sizing.

- Support owning runtime PSS glyph strings for horizontal/vertical scrollbar
  tracks, arrows, decorative ends, thumb segments and corners. Literal updates
  follow the existing cascade and prepare before publication; invalid glyphs
  retain the previous presentation. Unused literal storage remains sparse.

- Add opt-in fractional scrollbar thumbs with prepared one-eighth-cell block
  edges on both axes, exact large-range geometry and anchored dragging. Fluent,
  PSS and loaded-scene forms share the profile; theme/part colors keep priority.
  Fraction-only changes repaint shared controller projections without layout.
  Proportional length and travel are calculated directly in eighths. Managed
  scenes use bounded 120 ms transitions for wheel input, directional keys and
  dragging through the existing scheduler; zero duration disables motion and
  integral/ASCII profiles retain immediate behavior. Ordinary text stays on the
  cell grid. Include a complete declarative example and a terminal recording.

- Add optional precise POSIX thumb dragging with owning pixel/context metadata,
  bounded 1016/2048 negotiation and serialized runtime cell fallback. AUTO preserves
  ordinary cell input unless the caller declares the required host FIFO ordering;
  Windows native input keeps its cell backend. Physical pixel-host qualification
  remains pending. A complete Lyra example supports `--help` and `--fifo-host`.

### Changed

- Use family-specific default size policies for content-sized controls, fluid
  editors and form controls, and viewport-driven controls. Omitted policy now
  gives `LineEdit` and `Password` flexible width with a one-cell minimum;
  viewport controls, including `DataStateView`, flex on both axes. Explicit
  `SizePolicy{}` retains the legacy `AUTOMATIC/AUTOMATIC` behavior. Keep
  `.flexX()` where a call intentionally requests fill-width; layout containers and wrappers do
  not receive a blanket default change.
  Flexible children receive a bounded viewport inside scroll areas and managed
  dialogs; content-only dialog bodies remain compact. `Chart` now supports the
  common sizing API. The `Chart` and `ScrollArea` object layouts change; rebuild
  consumers together with the library. `ComboBox` and `DropDown` popups use the
  shared non-modal `Dialog` host and retain their configured popup caps.

- Preserve normalized native Windows wheel magnitudes, including fractional and
  multiple detents, in trailing `MouseInputEvent::wheelDelta` (default 1 for
  existing aggregate prefixes and discrete terminal reports). Scroll controls
  scale the configured distance by this magnitude. Mouse event and scroll option
  layouts change; consumers must rebuild, and structured bindings must account
  for the additional fields.

- Add ordered owning CSI 48 and DECRPM results through `InputStep::protocol` and
  `InputStatus::PROTOCOL`, independent of single-use input probes. Existing mouse
  and step aggregate prefixes retain trailing defaults, but extended aggregates
  and terminal virtual interfaces require clients to rebuild; structured bindings
  must account for the additional fields. TerminalError adds an owning protocol
  issue for a rejected unknown initial pixel context. This is not an old-binary ABI guarantee.

### Fixed

- Keep generated API index navigation valid with Doxygen 1.18, preserving
  destructor links and removing orphaned alphabet links from an ungrouped type index.

## v0.7.0 (2026-10-29)

### Added

- Add opt-in Unicode, ASCII and Nerd Fonts rounded, chevron, slash and backslash
  glyph profiles for frames, title caps and scrollbars. Fluent methods, pipe stages,
  PSS and loaded scenes share the named maps and explicit portable fallback. Profiles
  retain part patterns and literal overrides, and leave colors and geometry unchanged.

- Style scrollbar thumb start, body, end and single-cell segments independently
  with foreground, background, bold, italic and underline declarations. Each
  attribute falls back to the common thumb style; runtime, typed and compile-time
  PSS, including loaded scenes, share the existing state and layer cascade.

- Add independent scrollbar track, thumb and arrow presets, with owning per-axis
  thumb start/body/end/single glyphs. Fluent methods, pipe stages and loaded
  scenes share the existing preparation and part styles. PSS can select the same
  named part presets through the ordinary cascade; legacy defaults remain.

- ScrollArea and ScrollBar gain opt-in functional arrow buttons with key-step clicks,
  cancellable scheduler-based hold, separate glyphs and `scrollbar-arrows-*` styling.
  Existing decorative scrollbar ends and default behavior remain compatible.

### Fixed

- Keep bracketed button contours on the allocated edges and center captions
  inside them, including constrained widths. Preferred measurement and
  caption-only chrome retain their existing contracts.

- Preserve exact legacy `VirtualList` and `VirtualTable` resource schemas
  when extended sizing attributes are available.

- Reject a known active initial pixel mouse mode on every POSIX startup path
  with mouse reporting enabled, including legacy overloads and precision `OFF`.
  Startup returns `INPUT_PROTOCOL` / `INITIAL_PIXEL_CONTEXT_UNKNOWN` before
  changing mouse modes, so retained pixel coordinates cannot be read as cells.
  Disabling mouse reporting keeps its existing no-query behavior.

- Keep focused scrollbar tracks, thumbs, decorative ends and corners in the
  theme accent on the surface background. Block thumbs remain visible in dark
  and light themes; application and user part overrides keep their priority.

### Documentation

- Add complete declarative frame/title and on-frame scrollbar galleries with
  native GIF and PNG previews in English and Russian.

### Changed

- Store installed widget styles as shared immutable snapshots with optional
  frame, scrollbar, thumb-segment and glyph-profile blocks. Unbound widgets
  retain only a small handle, and equal values can share storage. The low-level
  `Widget::computedStyle()` now returns `const std::shared_ptr<const StyleSnapshot>&`
  instead of `const std::optional<ComputedStyle>&`: use a boolean test for presence,
  part accessors for sparse arrays, or `flatten()` for the complete owning value.
  Standalone `resolveStyle()` and `styleDefaults()` retain their flat-value API.

- `ComboBox` and `DropDown` now default to exact normalized label/token prefix
  matching. For example, `Pra` no longer includes Bratislava; `Pr2` has no match.
  Applications that need the previous one-edit completion can add `.fuzzy()` or
  `| ui::fuzzy()`. `.prefix()` / `| ui::prefix()` restore strict matching while
  preserving search budgets. Loaded choice settings accept `searchStrategy`.
  General `SearchOptions` and live suggestions keep their fuzzy default.

### Added

- Added `SizeMode::CONTENT` and fluent `fitWidth`/`fitHeight` plus per-axis
  minimum and maximum modifiers for sized widget recipes. Menus now prefer
  content size on both axes. PSS `min-width` now enforces a hard allocation
  minimum; combinations that violate it fail checked style updates or cold
  mounts. Existing applications that relied on `min-width` as a preferred-size
  floor or on menus filling spare space may see different layout or typed errors.
  Dialog and toast caps that conflict with hard minima now fail typed layout;
  their default small-viewport clamp remains in place.

- Added an action-backed retained `Menu` with compact declarative factories, keyboard and mouse selection, shared command captions and availability, Unicode rows and checked-state presentation. Menus reuse the same actions as buttons and explicit shortcuts; popup menus and command palettes remain separate features.

- Added model-backed `ComboBox` and `DropDown` with compact declarative factories, accepted-selection callbacks and worker-prepared popup rows. Editable drafts preserve ordinary LineEdit modes and Undo; source identities fence stale selections, and dismissed popups release their transient resources.

- Pull-request naming checks can select translation units from fresh compiler
  dependencies and the complete PR diff. Unsupported changes or incomplete
  dependency information retain the full check; release checks remain complete.

- Added a configurable bundle-script test timeout for slow development filesystems, preserving its existing default and all checks.

- Added indexed live suggestions by composing text sources with ordinary virtual lists. Immutable worker-built indexes provide bounded Unicode prefix/fuzzy top-K results, stable row selections and grapheme-safe bold/underlined highlights that remain distinct on selected rows; worker-owned index storage keeps large cache retirement off the UI path.

- FormField supports opt-in worker validation with pending/error presentation, exact draft/model fencing and the existing editing modes and Undo/Redo. Candidate and result-message budgets are configurable; ordinary synchronous validators keep their existing error policy.

- Added worker-prepared theme choices with retained latest preview requests, source/authority fencing and recoverable preparation errors. Existing synchronous choices remain available for small bounded factories.

- FindBar can search immutable scene models, snapshots and owning collections in the background, preserving exact source/query identities and grapheme-aligned owning match handles. Literal document search keeps its existing bounded synchronous path.

- Added fluent asynchronous button/key handlers with owning coroutine closures, relative timer waits and immutable background transformations. Scoped scene context is restored on every UI resume; recoverable start failures preserve an existing invocation.

- Added an optional bounded background executor with immutable typed result delivery, cooperative per-job cancellation, retained latest-intent admission, and an explicit terminal-restoration-before-join shutdown boundary. Hosted sessions borrow their executor.

- Added node-scoped UI delivery endpoints with separate queue admission and execution receipts, plus semantic button activation through typed refs. Worker endpoints retain no UI callback or scene ownership.

- Gauge refs accept checked finite value replacements and relative adjustments, with a reference-first recipe and a complete manual progress-workbench example. Fractional ranges, out-of-range rejection and loaded-scene compatibility are preserved.

- Added a complete search-journal example combining an operator field, two Unicode troubleshooting notes, selected-match summaries and a bounded event log.

- Added retained `FindBar` with bounded literal Unicode search, match navigation, context previews and document replacement. C++ recipes and loaded scenes share the query editor's editing modes, Undo/Redo and typed error reporting; match handles retain their source text and detect stale result sets.
- Added complete document-search examples with keyboard navigation and source switching. Search is case-sensitive, preserves grapheme boundaries and reports truncated match counts; regular expressions and replacement are not included.

- Added retained `FormField` composition with labels, help text, required-field checks and synchronous validation messages. Typed refs expose text, validation and focus; custom editors and loaded scene fields use the same composition.
- Added complete account-settings and scene-resource examples for form fields, including editing-policy boundaries, invalid drafts and first-invalid-field focus. Manually displayed pending validation remains a presentation-only state; the explicit worker-validator option starts asynchronous checks.
- Added a bounded retained `LogView` with Unicode wrapping, drop-oldest limits, manual reading anchors, follow-tail recovery and a visible status footer. Declarative refs and loaded scenes use the same append, clear and return-to-tail commands.
- Added complete native and loaded-scene log examples. Prepared numeric row indexes retain only visible owning text; selection, filtering, file tailing and asynchronous ingestion remain follow-up work.

### Changed

- MSVC applications linking `portals::core` inherit `/bigobj`, including through installed packages, so large declarative Debug translation units do not exceed the standard COFF section limit.

- Managed scenes apply their resolved background across the terminal viewport, including layout gaps and unused space. Theme changes update the surface automatically; application `Scene` style overrides remain effective.

- Documented complete UI client compilation measurements, separating compile/link and handler-edit observations from include-graph size and runtime benchmarks.

- LogView reuses wrapped rows when appending at the same width; retained row descriptors are still copied, while resizing rebuilds wrapping.

- The C++ naming checker supports bounded parallel analysis, grouped diagnostics and optional timing reports. CI and release checks use two workers while retaining the full translation-unit selection.

## v0.6.0 (2026-10-24)

### Added

- Scrollbars support frame-matched, minimal, ASCII and owning custom glyph skins,
  with independently styled track, thumb, ends and corner parts through PSS.
  Existing geometry and input behavior remain unchanged.

- Complete protected-password, checkbox, dialog, notification and loading-indicator
  examples pair C++ recipes with loaded scenes. Dashboard keyboard bindings use
  declarative scene modifiers while preserving key-repeat behavior.

- Frame titles support compact spaced, square, angle and round decorations,
  with owning custom ends and matching loaded-scene properties. Frame lines,
  title text and title ends can be styled independently through the existing
  runtime, typed and compile-time stylesheet paths. Existing literal titles
  keep their default appearance.

- `Spinner` and `ui::spinner` provide managed loading indicators with built-in
  presets, owning custom frames, labels, direction and reduced motion. Ref
  operations start, stop and relabel an indicator without manual timer ownership.
  Loaded scenes expose the same settings. Hidden, clipped and disabled indicators
  stop scheduling frames until they become eligible again.

- `ui::ActionSet` shares owning callbacks and presentation state across buttons
  and explicit `ui::onKey` bindings; scene attachment owns each set for the
  session. Shortcut metadata remains display text.

- Choice dialogs accept custom declarative content and six standard button sets
  through `ui::dialog`, with configurable captions, order and safe defaults.
  Existing message-box helpers remain available. An optional `.closeButton()`
  places a styled close control on the dialog frame; loaded resources expose
  the same action and close settings.

- CheckBox recipes support `.threeState()` and `ui::threeState()` cycle modifiers.
  `ui::onChange` composes typed value or commit-receipt handlers for CheckBox and
  ThreeState without manual binding tokens. Toast messages support compact
  severity methods and equivalent pipe modifiers, preserving their actions and
  other options.

- Frames accept compact `.framed(pattern, title)` and pipe calls. Scroll areas
  support `.scrollOnFrame()` and `ui::scrollOnFrame()`, preserving existing
  options, references and outer dimensions. The ordinary scroll guide shows
  a titled frame with its scrollbar on the edge.

- Sized recipes support `.framed()` and `ui::framed()` with built-in patterns,
  partial sides, owning titles and custom one-cell glyphs. Typed child references
  are preserved; dimensions address the outer frame. Loaded scenes accept the
  same settings and compact `frame="rounded"` presets. Scroll areas reuse their
  own frame, including tracks placed on its edges. Existing low-level options
  and APIs remain available.

- `Password`, `PasswordValue` and Ref-first `ui::password` provide protected
  single-line editing with native guarded storage and idle encryption on Windows
  and Linux. Values use scoped plaintext access; masks and `noEcho()` are prepared
  without retaining plaintext text/history. Editing modes, typed secure failures,
  protected model bindings and explicit opt-in paste use the existing scene
  lifecycle. Ordinary LineEdit password/no-echo display remains a plaintext editor.

- Initial control properties share typed sparse settings across native recipes,
  method and pipe modifiers, named defaults and loaded scene resources.
  Supported properties cover editor validation/history/display settings,
  layout and scrolling, frames, gauges, virtual lists/tables, charts,
  data-state views, help, dialogs, notifications and theme selectors.
  Code-bound models, factories and callbacks retain their existing ownership;
  unsupported properties fail with typed diagnostics during preparation.

- `SecureString` provides bounded move-only byte storage, scoped plaintext access,
  full-capacity wiping and native guard pages. Windows and Linux encrypt contents
  between scoped plaintext access by default. Page locking and Linux core-dump
  exclusion remain separately requested guarantees; unsupported platforms require
  explicit `WIPE_ONLY` storage with encryption disabled.
- Declarative grids support automatic placement, spans, shared header/body columns
  and sticky scrolling through the existing managed lifecycle. C++ recipes and
  loaded scenes retain the explicit low-level grid API.
- Named control variants and shared initial defaults through an owning
  `ui::ControlContext`, sparse instance settings and explicit resource
  definitions/defaults/scene blocks. Editor instances retain independent text
  and undo histories; variant and ancestor type selectors share normal specificity.
- `ThreeState` and `ui::threeState` provide a ready-made three-state checkbox
  through the existing managed binding. Native examples show named editor
  variants in C++ and resource form without manual history management.
- Label and button captions can observe a text field's visible draft or accepted
  value directly, including references declared later in the scene. Text-property
  assignment remains a one-time copy.
- Declarative `ui::onTextEdited` and `ui::onEditingFinished` handlers expose actual
  user edits and the existing Enter/focus-loss publication outcome without manual
  subscriptions or repeated validation.

- Theme selectors accept a catalog directly and own their existing selection model;
  an optional initial choice is applied after scene configuration. The same
  reference provides checked programmatic preview, commit and snapshot access.

- Scenes can declare dialog layers beside their ordinary body and create one overlay
  host automatically, while retaining explicit host configuration.

- Composite message dialogs and theme selectors support the canonical `ui::Ref<T>`
  syntax while retaining their existing handles, commands and observation lifetimes.
- Notification surfaces accept an observing `ui::Ref<Overlay>` as the first factory argument.

- `ui::runApp` accepts a factory returning an owning scene or a checked scene result,
  including pipe and command-line forms. Command-line help and errors are handled
  before invoking the factory or opening the terminal.

### Changed

- Separate control preparation into named semantic, schema, identity and settings
  stages while preserving validation order, materialization limits and mount cleanup.

- Document fluent header families, compiled lifecycle boundaries and contributor
  extension points, with grouped header navigation in the API reference.

- Clarify final integration qualification commands, full CTest and relocated
  package coverage, and the Release configurations that require separate runs.

- Fluent recipe property application shares the maintained control-field map
  without repeating its assignment implementation in public headers. Sparse
  values and property provenance retain their previous behavior.

- The UI umbrella delegates to focused construction, control, layout and scene
  headers. Existing includes remain supported; consumers can select the subject
  headers they use without loading the complete factory surface.

- Fluent recipe storage and control-property provenance are separated from
  control-specific construction while preserving existing recipe calls,
  setup order and error propagation.

- Typed and named widget references are available directly from `ui_ref.hpp`;
  typed scene lookups are complete in `ui_scene.hpp` without including UI recipes.
  Existing umbrella includes and reference behavior remain unchanged.

- Scene error-report formatting and factory-failure delivery now live in a
  separate implementation file. Public scene APIs, diagnostic output and
  callback-lifetime behavior remain unchanged.

- Managed observation recovery, diagnostic collection and style updates now live
  in separate implementation files, preserving the existing lifecycle and public API.

- Loaded-scene parsing and validation are separated from materialization, preserving
  source diagnostics, secret redaction and synchronous recipe capture lifetimes.

- The Linux naming check reuses authenticated Debian package downloads when a
  matching cache is available. Signed repository metadata is refreshed and all
  naming checks still run on every selected pull request.

- String scene-resource diagnostics identify their source as `<string resource>`
  instead of retaining the complete input document, including parse and limit
  failures. File-resource diagnostics retain the file path. Password resources
  reject nonempty literal and text-resource values; secrets enter through typed
  code bindings or checked providers.

- `SecureString` enables idle encryption by default on Windows and Linux. Linux uses
  bundled Monocypher authenticated encryption with nonblocking operating-system
  entropy and guarded key storage; protection failures never downgrade to plaintext.
  Explicit wipe-only storage now also requires `encryptWhileIdle = false`.

- Architecture reference now separates planned multiline editor contracts from
  implemented text fields and documents the syntax-provider evaluation and its
  limits. No multiline editor API or parser dependency is introduced.

- Native gallery, dashboard and custom-widget examples create their scenes inside
  the application error boundary after command-line parsing. Gallery and dashboard
  use the selector's owned model and automatic dialog host; dashboard callbacks
  retain their presentation data when the scene is moved out of its helper.

- Online documentation now follows `main` independently of releases, with a development marker, source revision and UTC build date. Release HTML archives retain their versioned documentation.

### Fixed

- Architecture export validation keeps historical source coordinates independent
  of current file lengths, so source archives and shallow checkouts remain usable
  after header refactoring. Pinned-revision anchor checks remain separate.

- Managed action adapters check scene lifetime before restoring admission state or
  recording callback results after defensive teardown during manual event routing.

- Message-dialog declarations preserve the caller's Win32 `MessageBox` macro and use consistent class names regardless of Windows header order.
- Unicode glyph declarations preserve the caller's Win32 `UNICODE` macro.

- Standard managed text controls now match their natural type selectors while preserving existing `Control` rules; explicit low-level targets retain exact matching unless they opt in. Rebuild the SDK and consumers together because `StyleTarget` gains a compatibility flag.
- Cold text lists retain their IDs, classes and custom type during preparation, including named references resolved before startup.
- HelpView content participates in managed styles and respects manual defaults; KeyHints paints its effective disabled appearance.
- Failed standalone HelpView mounting removes the entire partially constructed subtree.

### Documentation

- Grid guides now cover automatic placement, header and body regions, sticky scrolling, and declarative and explicit configuration examples.
- Offline HTML documentation retains links to GitHub workflow source files in packaged Pages artifacts.
- Refresh the HTML reference with an offline Doxygen Awesome theme, a light/dark appearance selector, and aligned language and sidebar navigation.
- Correct guide contracts and build instructions, synchronize English and Russian reading paths, and bundle complete example sources for offline use.
- Compile every complete documentation program in the ordinary test build, reusing existing guide targets without launching interactive terminals.


## v0.5.0 (2026-10-20)

- [Examples] The gallery and dashboard include the ready-made theme selector,
  with live previews, Apply and Cancel, while preserving their existing F2 shortcuts.

- [Added] A modal theme selector provides catalog navigation, live previews,
  checked cancellation and explicit recovery without replacing application/user
  styles. Optional post-commit delivery preserves independent callback and close
  errors; the view uses the existing dialogs and canonical shortcut routing.
- [Added] A checked theme-selection model previews catalog choices, atomically
  applies or cancels a preview and preserves application/user style overrides.
  External theme changes retire stale preview authority. A complete native guide
  demonstrates the model without introducing another event loop or theme registry.
- [Added] Annotated key bindings expose shared labels, availability and shortcuts
  through KeyHints and nonmodal HelpView. Weak observing handles support checked
  rebinding and removal without a separate keymap or manual presentation sync.
- [Added] Managed action handlers can return the complete checked ManagedError
  result while retaining its diagnostic receipt, original cause and first failure.
- [Docs] English and Russian guides now have separate navigation and search,
  paired language links, updated walkthroughs and a complete native quick-note example.

- [Added] Ready-made message, confirmation and unsaved-changes dialogs provide
  safe initial choices, owning localized captions and reusable observing handles.
  Callback and coroutine consumers share the existing UI loop and retain complete
  typed results; choosing Save requests an action without performing file I/O.

- [Added] Application-owned notifications with bounded queues, actions, persistent
  messages and expiry after first visible layout, using the existing Scheduler.
  Notification clicks preserve editor focus unless an action changes it explicitly.

- [Docs/Tests] A complete native nested settings form demonstrates editable fields,
  internal-state checkboxes and frame-edge scroll bars. Installed-package consumers
  check nested wheel ownership, focus reveal, clipping and capture retirement,
  and compile the same maintained guide.
- [Added] Retained modal and nonmodal dialogs share the existing tree and runner,
  with checked opening/dismissal, focus return, capture cancellation and body-anchor
  placement. A complete native settings guide and installed-consumer checks cover
  the public composition and error/cleanup boundaries.

- [Tests] Installed-package consumers check live editor words and graphemes in
  the same frame as an external model update, routed input, token identity,
  owning pins, failed-mount cleanup and idle redraw behavior. The complete
  native text-transform guide also compiles against the installed SDK.

- [Fixed] Browser gallery Debug startup uses an explicit configurable Wasm stack
  budget, with Debug stack overflow checks.

- [Added] Data-state presentation for ordinary content and prepared virtual lists/tables,
  with owning or read-only bound state, localized status labels, explicit retry and scoped animation.

- [Added] LineEdit supports an owning placeholder, immutable NORMAL/PASSWORD/NO_ECHO
  display policies and a checked undoable user Clear command. Protected modes suppress
  outbound copy/cut while allowing writable paste; plaintext models, getters and bounded
  history remain available to the application, without a zeroization guarantee.

- [Added] CheckBox supports explicit unchecked, checked and mixed states through
  typed Property/managed/declarative bindings. Boolean APIs retain their cycle;
  an explicit option enables a three-state input cycle. Mixed selection has a
  distinct text glyph, and aggregate helpers preserve partial update receipts.

- [Added] Scene-owned live caption/draft/committed text sources, bounded owning
  whitespace-token and grapheme transforms, and cold text-to-virtual-list recipes.
  Collection-bound lists preserve last good data on failure or origin retirement;
  changed tokens receive fresh IDs and missing selection clears on new bound lists.
  Explicit owning row collections also bind read-only managed sources to models.
- [Added] Ordinary scroll areas and standalone/shared scroll bars support exact
  offsets, wheel/key/track/thumb input, managed focus reveal, and reserved, overlay
  or frame-edge placement. Native sessions request checked held-button motion only
  for mounted scroll controls; scoped capture and scene cleanup preserve ownership.

- [Added] Read-only managed derived sources compute owning values from explicit
  state or earlier derived sources. Initial creation is atomic and checked;
  runtime failures preserve the last good output. Existing captions and managed
  observers accept the result and recover rejected notifications without polling.

- [Added] Scene-owned managed-state observers deliver the latest value through
  checked callbacks, with initial synchronization after reference publication,
  bounded dirty-preparation recovery and receiver-scoped cleanup.

- [Added] Labels and buttons accept owning text expressions and explicit shared
  scene-owned string state. Caption synchronization reuses managed dirty-frame
  preparation and preserves typed text failures. Read-only caption, draft and
  committed-text sources return owning snapshots without adding subscriptions;
  existing editor confirmation modes and undo history remain unchanged.

## v0.4.0 (2026-10-16)

- Add fluent `SceneResourceOptions::control<T>()` registration. Registration failures
  reach the existing `runApp` error handler before resource work or terminal open;
  checked `registry.add<T>()` remains available for explicit recovery.

- [Added] Lazy `ui::scene` and `ui::resource` accept owning scene text or an
  explicit file source. The bounded loader validates the complete grammar,
  allowlisted typed registry, IDs and localized text before managed mounting;
  file, parser, resolver and factory errors retain their typed cause and source
  position. Defaults cap source at 1 MiB, nodes at 4096, depth at 64, each text
  value at 64 KiB and properties per node at 16; depth cannot be configured
  above 64. PSS remains a separate existing stage.
- [Added] Managed `Ref` geometry reads return checked owning snapshots from the
  last successful final layout. Scene-owned `onLayout` observers deliver the
  initial and changed values on the existing scheduler outside tree frames;
  bounded queue recovery preserves the latest value, and EOF drains only these
  pending observations without bypassing the frame-rate cap.
- [Added] Style-layer benchmarks compare equivalent legacy and layered updates
  with scoped allocation/work counters; the quality adapter preserves raw
  samples and provenance for review. Counters cover documented allocation
  classes and phases, not total process memory or universal runtime cost.
- [Added] Focus scopes select their last eligible control or configured default
  on entry while preserving ordinary global Tab and Shift+Tab traversal.
- [Added] Focus-only activations restore the previous target after leaving a
  scope or hiding, disabling or removing it, including nested return order.
  These activations do not capture input or create a modal input shield.
- [Changed] Focus recovery retains the original managed blur diagnostic once,
  including when its callback removes the source control.

- [Added] Lazy named control lookup through `Scene::get` preserves exact widget
  identity across rename/removal and reports missing, duplicate and incompatible
  targets through the existing typed diagnostics and startup boundary.
- [Added] Exact-Ref PSS string/file stages reuse style layers and the existing
  resolver, including atomic metadata admission for unstyled targets. Theme
  replacement preserves application overrides without synthetic selector IDs.

- [Added] Owning range composition for `vbox`, `hbox`, `row` and `column`
  materializes consuming recipes immediately without retaining source views.
- [Added] Compact width/height/flex modifiers, a single-child border/frame,
  a determinate gauge and plain buttons reuse retained layout, painting and routing.
  Scoped PSS overrides support theme changes for these controls.
- [Changed] Layouts can constrain their children's content clip. The new optional
  virtual hook requires rebuilding C++ consumers together with the updated SDK.
- [Added] Offline architecture maps in English and Russian, an interactive viewer
  and a reproducible standard-library generator with source-archive checks.
- [Changed] The dashboard uses declarative size composition; a compact native form
  demonstrates a border, gauge, button actions, scoped styles and standard shutdown.

- [Added] Developer tools report observed Ninja translation-unit dependencies and
  public include relationships, separating link records, incomplete builds and
  unknown impact instead of presenting them as complete rebuild coverage.
- [Added] A local contract check planner distinguishes task preflight from full
  integration and milestone checks. Runtime exclusions remain unqualified; existing
  hosted compiler, package and documentation gates are unchanged.

## v0.3.0 (2026-10-15)

- [Added] Optional `portals::lyra` and `ui::lyra::cli` adapt native Lyra declarations
  to lazy command-line startup, with help/version before terminal acquisition and
  owning typed CLI diagnostics. Lyra 1.8.0 headers, BSL-1.0 notice and provenance
  manifest ship in the offline SDK. Read-only argument/environment snapshots and
  borrowed `ui::opts` supply launch data without a second application runtime.
- [Changed] The gallery is an ordinary `gallery::form(ui::opts(options))` function
  returning a lazy owning scene. Its native Lyra schema fills theme/color options
  before writer settings or mounting; internal editor/checkbox state and standard
  quit/theme handlers replace the stationary public wrapper and manual argv loop.

- [Added] Owning scene factories and configuration callbacks can opt into the
  existing UI-affine `Application` alongside `ManagedScene`; compatible one-argument
  callbacks keep priority. `Scene::onStop` owns one shutdown callback, runs it once
  before nodes/models retire, and preserves typed failures while attempting cleanup.

- [Changed] Public gallery, dashboard, custom-widget and editor-history examples
  use the owning declarative scene and standard `runApp` exit policy. Finite replay,
  low-level comparison and stress fixtures live under tests; their `--check` and
  `--stress` modes are no longer options of the interactive public executables.
  The installed consumer and offline bundles include the separate finite harnesses.
  Public introductory styles use runtime PSS strings; compile-time styles remain
  optional experimental material.

- [Added] Scoped current-scene `ui::quit()` and bare `ui::quit` key/click commands.
  Weak UI execution context follows setup and owned callbacks, restores across
  nested scenes and exceptions, and is suspended during independent cleanup.
  No current live scene is a safe no-op; explicit checked `SceneRef::quit` remains.
  Existing explicit quit actions and typed pointers remain supported; untyped
  `&ui::quit` now requires overload selection.

- [Added] Scoped short text-write setup failures preserve the original typed cause, operation
  and source before diagnostic allocation or observer reentry. The current void
  callback finishes; later setup and terminal entry are skipped, without rollback.
  Exact short-result provenance avoids duplicate reports in the same collector;
  manual recoverable reports and runtime text/editor behavior remain unchanged.

- [Added] Owning multi-stroke shortcuts with shared-prefix matching in the existing
  managed input path. `Ctrl+K+K` shares modifiers; commas allow independent stroke
  modifiers. Explicit event selections apply to every stroke. Pending commands
  cancel on Escape, focus or eligibility changes, with one configurable scoped
  timeout that never invokes delayed commands or requests idle redraw. Registration
  remains bounded and atomic, with typed ambiguity and reserved-cancel errors.

- [Added] Owning `ui::press`, `repeat`, `release`, `pressRepeat` and `keyActions`
  shortcut selections for text, typed chords and alternative groups. Selections
  admit exact native event phases, preserve typed construction errors and use
  the existing checked registration and callback adapters. The VT decoder still
  emits PRESS only; selectors do not synthesize backend repeat or release events.

- [Added] Short semantic key aliases, modifier chords and owning alternative
  bindings, including case-insensitive runtime shortcut strings. New commands
  default to press-only with configurable repeat and parser budgets; the legacy
  KeyEvent API retains its behavior. Modified text decoded by terminals uses
  the same input router, with typed syntax diagnostics and atomic registration.

- [Added] Deferred `ui::onClick(ref, callback)` pipe stages with scene-owned FIFO
  handlers, read-only click metadata, semantic modifier queries and explicit
  `stop()`/`stopPropagation()`. Handler counts are bounded and configurable;
  removal, hide, disable and cleanup stop further delivery safely.

- [Added] `ui::hbox`/`ui::vbox` aliases and a complete minimal click-handler
  example, compiled through the installed-package consumer. The usage guide
  documents callback lifetime, errors and the current explicit scene quit command.

- [Fixed] Click-chain allocation and retirement preserve checked out-of-memory
  behavior with MSVC Debug container proxies.

- [Added] A shared PSS v0 parser for C++23 constant strings and runtime owning
  documents, with bounded data descriptors, short typed selectors and source
  metadata for every declaration. Existing typed live themes and the legacy
  parser remain available.

- [Added] Native Scene styling from C++23 PSS descriptors, runtime bytes,
  owning documents and explicit native file paths, with shared source metadata,
  named layer upsert and checked runApp factory/setup integration.

- [Added] Opt-in DEFAULTS/THEME/APPLICATION/USER style layers with property-wise
  precedence, atomic updates and aggregate logical payload budgets. Theme switches
  and live theme parameters preserve overrides; stale theme controllers report
  typed errors. Legacy whole-sheet replacement remains available.

- [Fixed] Constant scene factories preserve immediate temporary expressions on
  MSVC 19.44 by using explicit typed defaults and union-free internal style storage.
  Public style values and compile-time validation remain unchanged.

- [Added] Bounded dashboard page caching, prefetch and a backend job queue that
  keep pending data loads progressing during continuous keyboard navigation.
- [Added] Owning model queries with separate query generations, in-memory
  projection and deferred providers using the existing scheduler.
- [Added] C++23 constant scene descriptions with structural checks and runtime
  attachment of references, bindings and callbacks through the retained core.
- [Added] Constant style rules with typed live parameters and atomic batch
  updates through the existing style cascade.
- [Added] UI-affine coroutine tasks for timers and provider replies, with typed
  failures, cancellation and late-reply handling on the existing scheduler.

- [Added] `ui::runApp(scene)` and the equivalent `scene | ui::runApp()` exit-code
  adapter, orderly `scene.quit()`, and an independent `reportOnError` modifier
  for structured final diagnostics after terminal restoration and cleanup attempts.
  Typed `scene.run()` remains available; gallery and custom meter use the adapter.

- [Added] Complete owning gallery and custom meter examples with equivalent method/pipe
  composition, preserved editor/shortcut behavior, typed failures and cleanup, and
  before/after replay checks across themes and color modes in the installed consumer.

- [Added] Owning lazy scenes with prepare/configure/run methods and small pipe stages,
  internal-state text editors, typed setup/run failures and explicit managed cleanup
  after native open failure. Preparation uses the existing runtime without terminal I/O.

- [Fixed] Scheduler creation reports MSVC Debug container allocation failures,
  and shutdown releases callbacks and queued snapshots without allocating,
  including reentrant cleanup under memory pressure.

- [Added] Ref-first UI recipes, compact selector ids, void or typed click actions
  with routed parameters, checked late button registration, and composable short
  key handlers using the existing managed input lifecycle.

- [Added] Interactive editor history example comparing IMMEDIATE, ON_COMPLETION
  and EXPLICIT drafts with read-only published model rows, compact Undo/Redo
  buttons and fluent append. Finite headless checks exercise VT input and the
  relocated installed package.
- [Fixed] Windows terminal flush returns promptly on cancellation under ConPTY
  pressure while retaining uncertain output until transport cleanup.

- [Added] Bounded LineEdit Undo/Redo with Unicode cursor and selection restoration,
  configurable grouping, limits and shortcuts, three publication modes, explicit
  programmatic history policies, and fluent editor commands with typed diagnostics.

- [Added] Specialized owning text history with staged Undo/Redo, grapheme-boundary
  cursor and selection restoration, separate typing/deletion groups, configurable
  operation and logical memory limits, and typed preparation failures. Editor
  integration is separate from this low-level component.
- [Changed] LineEdit defaults to immediate model publication after semantic
  validation. ON_COMPLETION confirms on blur/Enter; EXPLICIT preserves opt-in
  draft/Enter behavior. Input, clipboard and fluent changes share one policy;
  rejected intermediate text remains visible without publishing an invalid value.
- [Added] Optional scoped focus callbacks on existing EventRouter registrations,
  delivered synchronously without changing RoutedEvent or creating another runtime.
  Loss errors preserve best-effort gain; retired targets cannot receive subsequent
  input. LineEdit results identify input/fluent/blur triggers, and managed blur
  failures retain one diagnostic through preparation.
- [Added] Typed `ui::Ref<T>` text properties with `=` and `+=`, owning read-only
  concatenation with `+`, explicit resource resolution and scene diagnostics.
  Captions and LineEdit drafts keep their existing ownership, thread-affinity,
  conflict and text-validation contracts; rejected text mutations preserve text.
- [Added] Bounded scene-owned managed diagnostics with owning causal context,
  typed error details, `onError` notifications and inspect/clear/drain operations.
  Overflow, context-allocation failures and observer failures remain explicit;
  the existing runner and low-level error contracts are preserved.
- [Added] Owning `text` and `i18n` argument values with compile-time checked
  formatting and explicit resource resolution, preserving text-validation
  errors and the receiving display policy.

## v0.2.0 (2026-10-10)

- [Added] C++23 retained terminal UI core with UI-thread ownership, typed
  errors, bounded scheduling, event routing, focus and an application runner.
- [Added] Managed control lifecycle and owning `ui` descriptions for forms,
  layouts and custom widgets. Scenes manage bindings and preparation while
  the low-level tree and control APIs remain available.
- [Added] Properties and immutable model snapshots, virtual lists and tables,
  scrolling, Canvas and charts. Managed virtual views prepare from captured
  layout geometry and share pinned model snapshots within a frame.
- [Added] UTF-8 grapheme text and explicit terminal cell-width policies,
  including wide characters and combining sequences.
- [Added] Styles, selectable theme palettes and bounded causal diagnostics
  for input, scheduling and frame processing.
- [Added] Checked `formatText`, reusable `cellFormat`, typed table accessors
  and `tableColumns` recipes with automatic table-local column identities
  for fixed schemas. Explicit identities remain available for dynamic schemas.
- [Added] Optional `portals::aggregate` target for positional aggregate columns
  using standalone Boost.PFR headers; consumers do not need the full Boost
  distribution or C++26 reflection.
- [Added] `ui::grid` composition and constexpr `keyPressed` helpers.
- [Added] Minimal `portals::legacy` streaming compatibility for the original
  dxFeed `MarketDepthModelSample`, including its historical umbrella-header
  aliases. This is a limited migration boundary, not the complete 0.1.x API.
  See [compatibility and cleanup requirements](docs/legacy.md).
- [Added] Relocatable installed CMake package, vendored dependencies for offline
  source builds, headless tests, opt-in fuzz targets and installed-package
  consumer checks.
- [Changed] Gallery, dashboard and custom-widget examples use managed APIs;
  the gallery also retains an explicit low-level scene fixture. Documentation
  now has a reading path, complete examples, API contracts and offline Mermaid
  diagrams.
- [Fixed] Text-field caret visibility and orderly Windows terminal screen
  restoration in the example applications. After cancelled output, native cleanup
  waits for the console host before restoring the caller's screen and cursor.
- [Fixed] MSVC builds interpret project sources and string literals as UTF-8,
  independent of the Windows host code page.
- [Changed] Naming checks omit statistics about suppressed diagnostics while
  retaining project diagnostics and failure exit codes.
- [Added] Tag-triggered and manual release automation, version-specific release
  descriptions, release candidates, verified bundles and GitHub Pages deployment
  through Actions. Standalone PowerShell and Python commands prepare release PRs;
  merging a release PR automatically starts tag creation and publication.
  See [release process](docs/releasing.md).

### Known limitations

The managed and declarative APIs remain experimental; version 0.2.0 does not
promise a stable API or ABI. Native backends target Windows and POSIX/Linux;
macOS support has not been established.

With delayed range delivery, sustained scrolling can keep a virtual table
showing loading placeholders until the key is released. Continuous-scroll
loading improvements remain pending.

See [current limitations](docs/limitations.md) for platform, ownership,
shutdown and delivery boundaries.
