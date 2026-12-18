# Paint module map from REA (observations, 2026-11-27)

Source: installed `Microsoft.Paint 11.2609.441.0` (this machine). All facts below
are **static observations** from shipped PE exports; behavior is inferred only
where marked. No Microsoft code or assets are copied into this project.

## Artifact identity (verified)
- `mspaint.exe` SHA-256 `4428e7cd7a4486c41ff8e9a497def906b9e2630ef9603f4018416beacd813db7`
  — imports (evidence `ev_75c406af851fbb60ea1be2acb430fce3b6dc4c65db50c4fd0c12863a63f79d89`,
  complete: 79 DLLs, 1284 imports, 44 delay imports).
- Own modules imported by the executable: `BasePaint.dll`, `PaintTools.dll`,
  `ImageProcessing.dll`, `ProjectFile.dll`, `RestartRecovery.dll`, `PGS.dll`,
  `PaintAIManager.dll`, `AIServices.dll`, `PlatformHelpers.dll`.

## Module → responsibility (from exported symbol names)

| Module | Evidence ID | Exports | Observed responsibility |
|---|---|---|---|
| `PaintTools.dll` | `ev_2771fce7cf12cd281d9fcffcc35cc34f63bfac2045011e79832a4ba5606a264e` | 122 | Tool classes and the `CPaintTool` virtual interface |
| `BasePaint.dll` | `ev_4c7ccd8f9c9b806aba168aeefc967eb63904893b4e4b6ff3ec0f9b762aa10a9b` | 197 | Image model, drawing operations, shape factory, attributes, WIC/GDI+ utilities, telemetry |
| `ImageProcessing.dll` | `ev_550f6d592f6eff763bcf27835a82ce7edd3bc8865b16f9e06f4206cece168fe2` | 11 | Codec/loader layer (`LoadFileImage`, `LoadStreamImage`, encoders/decoders, property store) |
| `ProjectFile.dll` | `ev_97afa9f8475eba627c862ac37a4c44409db97660c5d991b60e91364dbb66ac7f` | 29 | Layered project file (`LayerStack`, `ImageLayer`, `Background`, `Save/Load/Backup/Restore`) |
| `RestartRecovery.dll` | `ev_d587df81b2694c880716d75c00d2f571c95996114cd95c901df3f7d9099d048a` | 40 | Autorecovery (`RecoveryHandler`, `RecoveryData`, `RestartHandler`) |
| `PaintUI.winmd` | `ev_a1d7d75bbff2a93c6e9753a8dd7a78d7d74420f06e0fa35981c16654bd908b89` | metadata complete | WinRT UI contract: 588 types, 4185 methods, 2128 properties |

`PaintTools.dll` imports (evidence `ev_f837b3a3379cbc6abe41ea947fe04610f8105cfd997ef5e995f966c0b10a234e`, complete: 19 DLLs / 210 imports) include **gdiplus.dll**, `BasePaint.dll`, `PGS.dll`, `PlatformHelpers.dll`, `ole32.dll` — GDI+ is part of the tool rendering stack.

## Observed tool classes (PaintTools.dll)
`CPaintTool` (base), `AirBrushTool`, `CAutoShapeTool`, `CBezierTool`, `CBrushTool`,
`CCalligraphicTool`, `CLineTool`, `CPaintPolygonTool`, `CPencilTool`, `CRectTool`,
`CShapeTool`, `CSkeletalStrokeTool`, `CStrokeTool`, `EraserTool`, `FloodTool`,
`FreeFormSelectionTool`, `GenerativeFillTool`, `InactiveTool`, `MagicEraserTool`,
`MaskBasedSelectionTool`, `ModifiableTool`, `NewGenerativeFillTool`,
`ObjectSelectTool`, `PickColorTool`, `SelectionTool`, `TextTool`, `ZoomTool`.

## Observed `CPaintTool` virtual surface
`ActivateAsync`, `DeactivateAsync`, `CanBePreviousTool`, `ToggleWithPrevious`,
`Kind`, `Id`, `CursorId`, `GetCursorVisual`, `GetThickness` / `SetThickness`,
`GetThicknessItemList`, `GetToleranceAttributeId`, `GetOpacityAttributeId`,
`StartPreview` / `EndPreview`, `OnStylusDown/Move/Up/InRange/OutOfRange`,
`OnDeltaStarted/Movement/Stopped`, `OnKeyDown`, `OnTab`, `OnCancel`, `OnClear`,
`OnFocus`, `OnResize`, `OnRotate`, `OnSkew`, `OnFlipHorizontal/Vertical`,
`OnInvertColor`, `OnInvertSelection`, `OnSystemEvent`, `AdjustPointsForConstraint`,
`Query(TOOLACTION)`, `IsDrawing`, `IsEditing`, `IsCreatingOrEditing`,
`HasBeenModified`, `SelectAll`, `ReplaceContent`, `RegisterPaintAppServices`.

**Inference:** the workflow is a tool state machine driven by stylus/pointer
events with per-tool attributes (thickness, tolerance, opacity) and preview
commits — not a sequence of modal dialogs. Our `src/tools/tool.h` mirrors this.

## Observed operations (BasePaint.dll)
`CDrawStrokeOperation`, `CDrawLineOperation`, `CDrawBezierOperation`,
`CDrawPolygonOperation`, `CDrawShapeOperation`, `CDrawRectAutoShapeOperation`,
`CDrawAutoShapeOperation`, `CapsuleStrokeOperation`, `EraserStrokeOperation`,
`EraserOperation`, `DrawAirBrushOperation`, `FloodFillOperation`,
`StampStrokeOperation`, `TextToolOperation`, `SelectionOperation`,
`MaskBasedSelectionOperation`, `ObjectSelectOperation`, `GenerativeFillOperation`,
`ModifiableToolOperation`.

**Inference:** operations are the undoable units; tools create operations and
commit them. Our `src/core/operation.h` mirrors this split.

## Observed `Image` API (BasePaint.dll)
`Create`, `Bitmap`, `Graphics`, `HBitmap`, `Hdc`, `D2DBitmap`, `WicBitmap`,
`Size`, `Clear`, `Crop(RECT, ...)`, `Resize(SIZE, ResizeMode, ResizeDirection)`,
`Rotate(double)`, `HorizontalFlip`, `VerticalFlip`, `HorizontalSkew(int)`,
`VerticalSkew(int)`, `InvertColors`, `HasTransparentPixels`,
`CommitD2DBitmapChanges`, `InvalidateD2DBitmap`.

## Observed shape factory (BasePaint.dll)
`CreateRectangle`, `CreateRoundedRectangle`, `CreateEllipse`, `CreateTriangle`,
`CreateDiamond`, `CreatePentagon`, `CreateHexagon`, `CreateFivePointedStar`,
`CreateFourPointedStar`, `CreateSixPointedStar`, `CreateHeart`, `CreateLightning`,
`CreateLeftArrow`, `CreateRightArrow`, `CreateDownArrow`, `CreateUpArrow`,
`CreateCloudCallout`, `CreateOvalCallout`, `CreateRoundedRectangularCallout`.

## Observed command surface (telemetry names, BasePaint.dll)
`TraceFileNew`, `TraceFileOpen`, `TraceFileSave`, `TraceFileSaveAs`,
`TracePrint`, `TracePrintPreview`, `TracePrintSetup`, `TraceProperties`,
`TraceRedo`, `TraceDelete`, `TraceCrop`, `TraceFlip`, `TraceGrid`,
`TraceRulers`, `TraceThumbnail`, `TraceFullScreen`, `TraceInvertColor`,
`TraceImageTransparent`, `TraceSetWallpaper`, `TraceColorChanged`.

## Utilities observed
`NormalizeAngle`, `ToDegree`, `ToRadian`, `RotatePoint`, `IsValidSkewValue`,
`ComputeRotatedDestinationSizeAndPoints`, `DIBNumColors`, `PaletteSize`,
`IsWin30Dib`, WIC/GDI+ conversions (`CreateWicBitmap`, `CreateHBitmap`, `ToColor`,
`WithAlpha`).

## PaintUI.winmd type inventory (REA CLI, 2026-11-27)
The MCP response could not carry the complete winmd member inventory (10 MiB
transport budget), so the REA CLI was used on the **vendored** copy:
`rea inspect-managed-members reference\paint-11.2609.441.0\PaintUI.winmd
--detail summary --evidence-bundle <path>`. Parent evidence
`ev_87e30a63adcf9e19b82eef55126af169a685bcb6270df94f16b4b6f1c77c35a5`
(complete: 588 TypeDefs, 4185 MethodDefs, 2128 properties, MVID
`9f3e7b49-189c-4939-8e08-1371ae93e3b0`). Observations relevant to our shell:
- Command/UI surfaces: `PaintCommand`, `PaintCommandOrigin`, `CanvasAction`,
  `CanvasActionsViewModel`, `CanvasContextMenuViewModel`, `CommandKeyboardAccelerator`.
- Toolbars/tool state: `ToolsToolbar`, `ToolsViewModel`, `ToolKind`,
  `ColorsToolbar`, `ColorsViewModel`, `ShapesToolbar`, `SelectionToolbar`,
  `TextToolbar`, `BrushSize`, `BrushSizeSlider`, `ZoomSlider`, `ZoomMode`,
  `Ruler`, `StatusBar`, `StatusBarViewModel`, `Canvas`, `CanvasThumbnail`.
- Dialogs: `EditColorsDialog`, `ResizeAndSkewDialog`, `RotateCustomDialog`,
  `ContentDialogService`, `MessageBoxDialog`.
**Inference:** the command set and toolbar/dialog layout we implemented matches
the reference UI categories. Names were read from metadata only; no CIL body
was executed and no command ID values are claimed. Cloud/AI types present in
the metadata (e.g. `GenerativeFillCommandBar`) are observation-only and remain
excluded from our implementation.

## UI labels / tool set from the shipped resources (2026-11-27)
- `inspect_pe_resources` on vendored `PaintUI.dll`:
  `ev_6a1ae6c4c6f3937f5a3e25053d4e00d98f00437c7341a8cde4f339ea145eecaf`
  (2 resources; no icon groups — UI definitions live in `PaintUI.pri`).
- Read-only string inventory of the installed `PaintUI.pri` gave the source's
  tool/shape names: `PencilTool`, `AirBrush`, `CalligraphyPen`, `EraserTool`,
  `FillTool`, `ColorPickerTool`, `MagnifierTool`, `TextTool`, `LineTool`,
  `CurveTool`, `PolygonTool`, `RectangleTool`, `OvalTool`, `RoundedRectTool`,
  `RectangularSelectionLarge`, `FreeFormSelectionLarge`, plus 14 auto-shapes
  (`RightTriangleTool`, `DiamondTool`, `PentagonTool`, `HexagonTool`,
  `FivePointStarTool`, `FourPointStarTool`, `SixPointStarTool`, `HeartTool`,
  `LightningTool`, four arrow tools, three callout tools).
**Inference:** our tool labels were aligned to those names (`Oval`,
`Calligraphy pen`, `Color picker`, etc.) and the 19 auto-shapes were added as a
`Shapes` menu. Per the later user request for an exact UI copy, 18 light-theme
tool SVGs from `Assets\theme-light\` are now vendored in
`reference\paint-11.2609.441.0\ui-assets\`, and `tools\rea\make_icons.py`
renders them to `assets\icons\*.png` (24×24, transparent) used by the Win32
tool box and ribbon. No cloud/AI artwork, licence or NOTICE text was copied.

## Explicitly excluded by user instruction (2026-11-27)
No licence or cloud modules are copied or reimplemented. The installed app also
contains `AIServices.dll`, `AIServicesCS.dll`, `AIStore.dll`,
`PaintAIManager.dll`, `c2pa_c.dll`, `Watermarker.dll`, `ProvenanceHelper.dll`,
`Reporting.dll` and generative-fill tools/operations. These were observed only
as names during PE inspection; they are out of scope for PaintRebuild. No
LICENSE/NOTICE file from a sibling project is carried in this repo.

## Unknowns (do not claim without evidence)
- Exact default thickness/tolerance values and palette colors are not in the
  export table; they must come from resources or runtime observation.
- `PaintUI.winmd` **type names** are now inventoried above via the REA CLI;
  exact numeric command/resource IDs and CIL behaviour remain unknown (no
  decompilation or runtime observation was performed).
- Version 6.2410 (MSPaint bridge) module layout not yet compared.

## UI fidelity audit (2026-11-28, current machine `C4-CLINIC`)

**Source availability (observation):** Paint 11 is not installed here; only the
vendored bundle is available, and it lacks the `mspaint.exe` named in its
manifest. The source machine was `DR-WADOOD-HP15` (see `REA_SOURCES.md`). No
UIA tree or screenshot of the reference app is stored in the repo, so claims of
a pixel-exact copy are **not provable** from local evidence.

**New REA observations:**
- `inspect_pe_resources` on vendored `PaintUI.dll`
  (`ev_7dd1b23f4ca6250de15705c35192a3eeda66dd39be01ccf5f51489e5178150ab`,
  complete) found exactly two resources: RCDATA #387 (77,765 bytes) and
  RT_VERSION #1, no icon groups. The RCDATA payload was read once for
  classification and is third-party licence text — not XAML/layout — and is
  deliberately not copied anywhere in this project.
- `inspect_managed_artifact` on `PaintUI.winmd`
  (`ev_d339ea33e8b4c772c7562b9971e657f3fcd6db90ddd98aebbfc7c27912227e56`,
  complete): 588 TypeDefs / 4185 MethodDefs / 2128 properties; MVID
  `9f3e7b49-189c-4939-8e08-1371ae93e3b0`.
- Full type inventory (`ev_faf81e8c40ffa72b15afde9b1aa25548817a9e9ed4b53dfbe7e49fd693165168`)
  and focused UI-type member inspection
  (`ev_ffbc7e541f699b0558b50d31a48024ae87108aa05b337c4e3939326cefa6a9e6`,
  276 selected methods) confirm source UI contracts including
  `SelectionCommandBarViewModel` (Cut/Copy/Paste/SelectAll/ClearSelection),
  `ImageToolbarViewModel` (CopyMerged, ShowResize, Rotate90Right/Left/180,
  RotateCustom, FlipHorizontal/Vertical, InvertColors), outline/fill style
  commands (None/Color/Crayon/Marker/Oil/NaturalPencil/Watercolour) and
  `RotateCustomDialogViewModel.RotationAngle`.

**Source icon extraction (2026-11-29):** `inspect_pe_resources` was run over
every vendored Paint 11 DLL (`ev_d5a53bf9…`, `ev_861d71f5…`, `ev_15ac8025…`,
`ev_e2a285b2…`, `ev_a83fcd95…`, `ev_755b599d…`, `ev_82d7fb5d…`, `ev_e2e8734e…`)
and the installed PaintStudio DLLs (`ev_fc36e9b4…`, `ev_159c1d74…`,
`ev_dec18c9c…`, `ev_9f303e36…`, `ev_4b220376…`, `ev_9cb2e15b…`). Observation:
**no icon groups exist in any of them** — only version/manifest RCDATA and
cursor resources. Therefore the genuine glyph sources available are the 49
Paint 11 SVGs in `reference/paint-11.2609.441.0/ui-assets/` plus the real
`Assets\Dial\Undo.png` in the installed MSPaint 6.2410 package (copied to
`reference/mspaint-6.2410/Undo.png` as read-only evidence; that package is a
different Paint version, recorded as such). Windows/PowerPoint clipboard glyphs
come from the sibling rebuilds with owner permission. All are re-rendered at
the exact sizes the shell draws (16/18/20/24 px) by `make_icons_exact.py` and
`make_qat_icons.py`, eliminating GDI downscaling blur.

**Source icon sizing / palette geometry (2026-11-30):** vendored SVGs declare
native 16/18/24 px viewBoxes; icons are now rendered at that native size and
the shell clamps draw size to it (no enlargement). Palette swatches use a
square centre-based box so they remain circles under command-bar scaling. The
separate menu strip was removed; File and Menu live in the tab row.

**Sibling asset wiring (2026-11-30):** all applicable `ppt_*.png` and
`office_*`/`ms_*` glyphs are now rendered at the exact sizes the shell draws
and wired to commands (Text colour, opacity/tolerance sliders, Flip/Rotate,
Outline/Fill/Size dropdowns, View New/Full screen). PowerPoint-only glyphs with
no Paint counterpart (comment, compare, accessibility, read-mode) remain staged
as owner-permitted evidence, not wired to invented commands.

**Print setup (2026-11-29):** source `TracePrintSetup` now has a counterpart:
File > Page setup uses the native `PageSetupDlgW` and stores margins and
orientation; printing lays out inside the configured printable area.

**Tolerance and resolution (2026-11-29):** the source `GetToleranceAttributeId`
and `StatusBarViewModel.SetPrintResolution` are now represented by a Fill-tool
tolerance slider (attribute 2, 0-255) in the left panel and a `N DPI` status-bar
field. Exact source slider ranges/positions remain an evidence unknown.

**Mask-style selection (2026-11-29, closed 2026-11-30):** the REA-named
`InvertSelection` command is a four-region "image minus rectangle" mask on
`SelectionTool`. Free-form (lasso) selection now also uses a real point-in-
polygon test (`PointInPolygon`) for Copy/Cut/Delete, so only pixels inside the
drawn polygon are affected; the dotted outline and rectangular resize handles
remain. Copy/Cut/Crop/move are disabled for inverted (non-rectangular) results,
matching the source's enabled-state contract. No CIL body was copied; the
containment algorithm is a clean-room implementation of the observed contract.

**Image Properties / status units (2026-11-29):** `ev_376dbe9e…` confirms
source `Units`/`SelectedUnitIndex`/resolution state. Our Image Properties
dialog now exposes Pixels/Inches/Centimetres plus DPI X/Y with conversion; the
status bar displays canvas size in the selected unit. `RunModal()` was also
fixed to stop wiping caller-initialised dialog state (observed via screenshot:
the dialog had shown 100×100 instead of the live 800×600 image).

**Icons extracted from the installed MS Paint (2026-11-29):** the PC's
`Microsoft.MSPaint_6.2410.13017.0` package exposes 17 genuine UI glyphs in
`Assets\Dial`; all were copied read-only to `reference/mspaint-6.2410/Dial/`
by `tools/rea/make_paint_dial_icons.py`. Source-white glyphs are tinted to the
shell's dark icon colour and rendered at 16/18/20/24 px. The Rotate, Flip,
Size, Zoom and Edit Colors command-bar buttons and the QAT Undo glyph now use
these real MS Paint assets. This package is an **older** Paint version than the
11.2609 vendored bundle; it is recorded as such, not presented as Paint 11
evidence.

**Workflow contract evidence (2026-11-29):** focused `inspect_managed_members`
(`ev_376dbe9e5e80331476f1c0a1bbaed1fce799cf9e9c1f63dcc2d62c0f62a7f1be`,
retained parent `ev_452b2641cc7dc8c6eb4cf40158c6da68471e6f86e269053cb8da87f4b53046ab`)
confirms the source UI command/state surface:
- `CanvasContextMenuViewModel` exposes enabled/visible state and commands for
  Cut/Copy/Paste/CopyMerged/SelectAll/InvertSelection/ClearSelection/Crop/
  Resize/Rotate/Flip/InvertColors and outline/fill brush styles.
- `TextToolbarViewModel` exposes `TextSize`, bold/italic/strikethrough/
  underline, left/center/right alignment, background-fill toggle and
  font selection (`FontItems`/`SelectedFontItem`).
- `ImagePropertiesDialogViewModel` exposes units, resolution, width/height
  validation and size-on-disk; `StatusBarViewModel` exposes file size, print
  resolution, display units and zoom controls.
- `RotateCustomDialogViewModel` exposes only `RotationAngle`/`HasError`
  (no orientation property in this build — earlier note corrected).
These are metadata observations only; no CIL body, numeric resource ID or
runtime behaviour was inspected.

**Observed defects in our UI (screenshot + gdb, 2026-11-28):** icons were blank
because `GetIcon()` looked only in `<exe dir>\assets\icons` while the PNGs are
at the repo root; compact labels were truncated; enabling icons exposed a
4x source overrun in `DrawToolIcon` that crashed the app. All three are fixed
in this session, and the REA-observed Cut/Copy/Paste/Select all/Clear image
commands were added to the Select dropdown.

**Remaining gaps (inference/unknown, not yet implemented):**
- WinUI3/XAML visual fidelity (rounded corners, animations, exact typography)
  is not achievable with the current hand-built GDI shell; no XAML resource is
  present in the vendored bundle.
- Exact palette RGB literals remain unavailable from artifacts (previous
  unknown, unchanged). Session 41 adopted measured Office 16 visual tokens and
  three generic clipboard icons from the sibling rebuilds with owner
  permission (`src/app/ui_theme.h`, `assets/icons/office_*.png`). That is a
  closer Microsoft basis than invented literals, but it is not Paint-verified
  and is recorded as inference, not source evidence.

**Closed in Session 40:** `CopyMerged` is exposed as Edit > Copy merged and
copies the whole image regardless of selection.

**Closed in Session 39:** shape outline/fill brush styles. `ShapeBrushStyle`
and deterministic coordinate-noise rendering implement None/Color/Crayon/
Marker/Oil/NaturalPencil/Watercolour for both outline and interior, exposed in
the Outline/Fill dropdowns. This is a clean-room interpretation of the
metadata command names; the exact CIL rendering algorithms were not inspected.

**Closed in Session 38:** `RotateCustomDialogViewModel.RotationAngle` now has an
equivalent — "Custom rotate..." opens a signed-angle dialog with optional
horizontal/vertical flips and commits one undoable `Image::Rotate` operation.
No CIL body or numeric resource ID was inspected; the dialog is a clean-room
Win32 reconstruction of the metadata-described contract, not a copied XAML UI.

## Extracted Colors & Font Evidence (2026-11-28)
- **SVG color literals** extracted from `reference/paint-11.2609.441.0/ui-assets/*.svg`:
  - Accent blue: `#005FB8` (7 occurrences) / `#005FB7` (12 occurrences) -> applied as `ui_theme::kSliderFill` and `ui_theme::kBtnCheckedBorder` in `src/app/ui_theme.h`.
  - Primary/secondary ink: `#373737` (3 occurrences) and `#555555` (1 occurrence) -> applied as `ui_theme::kTextPrimary` and `ui_theme::kGroupText`.
- **Font family** extracted from `reference/paint-11.2609.441.0/mspaint.exe`: `Segoe UI` (used across `src/app/main.cpp`, `src/app/dialogs_win.cpp`, and `src/app/text_render.cpp`).

**Closed in Session 52:** Selection dropdown now exposes a *Transparent selection* toggle (paint workflow behavior), and paste honors it by treating the current background color as transparent via `Image::Blit(..., transparent, key)` / `Clipboard::Paste(...)`. This is a clean-room reconstruction of standard Paint selection semantics, not a copied resource; exact numeric command IDs remain an evidence unknown.

**Closed in Session 53:** selecting the Text tool now swaps the contextual
command bar to a Paint-style Text tab with font-family and size dropdowns,
Bold/Italic/Underline/Strikethrough toggles, an Opaque/Clear background
toggle and a Done button. `TextFormat` carries these settings into both the
in-place Edit control and the committed GDI rendering. Clean-room Win32
reconstruction of the metadata-described text controls; exact Paint 11 font
list and numeric IDs remain evidence unknowns.

**Closed in Session 55:** dragging inside an active rectangular or free-form
selection now moves its pixels (Paint's move-selection workflow), showing a
SIZEALL cursor and committing one undoable `SnapshotOperation`; the source
area is cleared to the background color and the Transparent selection toggle
controls whether the selection's background is keyed out. Free-form selections
are approximated by their bounding rectangle during the move.

**Sibling style alignment (2026-11-28, Session 58):** measured Windows-app
tokens from `E:\projects\word_rebuild_v2\src\app\word_theme.h` (owner
permission, same family as Session 41) were re-declared in our own
`src/app/ui_theme.h`: #CDE4FF checked button fill, #E1E1E1 card border,
#242424 status ink, #E1E1E1 status hover, ruler tick #808080 / text #5A5A5A,
and a two-step #B4B4B4/#D2D2D2 canvas shadow. Paint-specific SVG-extracted
accent (#005FB8) and ink (#373737/#555555) are preserved. No sibling code,
assets or licence/NOTICE files were copied or linked.

**Sibling font manager (2026-11-28, Session 59):** adopted the sibling
WordRebuild v2 `Fonts` pattern (re-declared, not copied) as `ui_theme::UiFonts`:
Segoe UI/ClearType ribbon 9pt, group captions 7.5pt, status 9pt, ruler 7.5pt,
plus title/bold faces. Initialized once in `wWinMain`, used for command-bar,
group, left-panel, status and ruler text, and released on exit.


## Native Word / PowerPoint REA pass (2026-11-28, Session 62)

User asked to use or REA the native C++ Word/PowerPoint apps for Fluent style
and polished icons. Observations (read-only, no execution, no binaries copied
into the app):

- `inspect_pe_resources` on `C:\Program Files\Microsoft Office\root\Office16\WINWORD.EXE`
  (SHA-256 `6ed91c730364bf761c6d73ab56aa43864e21bf42aaa7f5cf38e4c2ac7f3e0ee7`)
  returned 223 resources / 13 icon groups, evidence
  `ev_968d6e4cd5eb336dcbb926c8236b81761622016216311fc0087a7af639efcf38`.
  Types are RT_ICON/RT_GROUP_ICON/RT_VERSION/RT_MANIFEST plus EDP markers —
  application icons, not ribbon glyphs or XAML.
- `inspect_pe_resources` on `...\POWERPNT.EXE`
  (SHA-256 `bb6d0bf603c1cce35479fb6cf6214a5d97333e9be08d5eb78ec21f490e8d2649`)
  returned 250 resources / 11 icon groups, evidence
  `ev_47408e8e83889d171ad5f67f56c5978babedae18b64bab2429bd0d8f97284516`;
  same resource classes, no readable style sheet.
- `inspect_pe_resources` on `...\vfs\ProgramFilesCommonX64\Microsoft Shared\OFFICE16\MSO.DLL`
  (SHA-256 `87d25ec88be01599b3565a20ae04345328893fd381cfeb4f64cb069cac953d7d`)
  returned 67 resources including `UIFILE` entries and type 257 blobs,
  evidence `ev_83ac36b4ea1e723a240d5e80bd65dd1ec401f30882920f0afe064adbb944a600`.
  Payloads are binary NUB tables; only the words `Fill`/`Stroke` were observed.
  No literal RGB/hex Fluent palette or XAML was recovered from these blobs.

Inference: the shipped Office PE resources in these exes/DLL do not expose the
polished ribbon glyphs as readable assets; the sibling WordRebuild v2 project
already carries owner-captured Word 16 PNG glyphs with permission (same basis
as Session 41's clipboard icons). Session 62 therefore vendored six more of
those sibling PNGs (`office_bold/italic/underline/strikethrough/font_color/zoom`)
and used the four style ones as icon-only toggles in the Paint Text tab while
keeping the Paint-specific palette and command layout.

Unknowns: exact PowerPoint ribbon glyph set and any Fluent colour literals held
in the binary NUB UIFILE payloads remain unrecovered; this is not evidence of
their absence, only of the current parser/format boundary.

**Fluent chrome pass (2026-11-28, Session 63):** enabled Win11 DWM rounded
window corners (`DWMWA_WINDOW_CORNER_PREFERENCE`=2) and Mica system backdrop
(`DWMWA_SYSTEMBACKDROP_TYPE`=2) alongside the existing caption colors, and
replaced flat command-bar / left-panel / status-bar fills with subtle vertical
Fluent gradients (#F9F9F9 -> #F3F3F3; #FAFAFA -> #F5F5F5) plus a top-edge light
on hovered/checked buttons. Clean-room GDI implementation of observed Windows
app styling; no Microsoft assets linked.

**Fluent ribbon tabs (2026-11-28, Session 64):** added a 30px ribbon tab
row (Home / View) above the command bar with an accent underline on the
active tab; the View tab toggles rulers like Paint's View menu. Command bar,
left panel and status bar use vertical gradients, with a top-edge light on
hovered/checked buttons. Verified visually from a PrintWindow capture.
Note: `TRIVERTEX` colour components are 16-bit intensities, so the helper
scales 8-bit COLORREF channels by 257; the initial unscaled version rendered
black and was corrected before commit.

**Custom Fluent menu bar (2026-11-28, Session 65):** the classic Win32 menu
strip is hidden; the HMENU tree is retained and shown via a custom-drawn
File/Edit/View/Image/Help bar above the ribbon tabs, with hover highlight and
popup menus opened with `TrackPopupMenuEx`. All menu check-state updates now
use the retained `g_mainMenu`. Verified with a `PrintWindow` screenshot.

**DPI awareness (2026-11-29, Session 70):** startup now requests
per-monitor DPI awareness V2 (`SetProcessDpiAwarenessContext(-4)`) with a
`SetProcessDPIAware` fallback, keeping the custom Fluent chrome crisp on
scaled displays. No workflow or asset changes.

**Text alignment (2026-11-29, Session 82):** `ev_376dbe9e…`
(`TextToolbarViewModel`) exposes left/center/right alignment; the contextual
Text tab now has three alignment buttons. `TextFormat::align` drives both the
in-place Edit control (`ES_CENTER`/`ES_RIGHT`) and `RenderTextIntoImage`
(`DT_CENTER`/`DT_RIGHT`) so committed text matches the selected alignment.

**Polygon mask selection closed (2026-11-30, Session 84):** the last
workflow approximation noted in the evidence log is now implemented:
free-form selections use a ray-cast polygon test (`PointInPolygon`) for
Copy/Cut and Delete so only pixels inside the lasso are copied or erased,
instead of operating on the whole bounding rectangle. The dotted polygon
outline and rectangular resize handles remain as before. Selftest coverage
added for containment; 142 checks, 0 FAIL.

**Sibling ribbon evidence (2026-11-30, Session 91):** REA
`inspect_pe_resources` on `I:\reverse-projects\ppt_rebuild\build\pptrebuild.exe`
(SHA-256 `3e7bc4ef717e6f90be7b616eae244229588a7002241affca333e9b4d5fe4d0b7`,
evidence `ev_b65cc046808e881e8fd71e6e4bb20523d2ef8d812f3d6bf42bc580b2b6f1a64f`)
and `E:\projects\word_rebuild_v2\build\wordrebuild.exe`
(SHA-256 `44a5529a221b6c440195acb069b17c63eaab76be252843f1fabfac78665f3fe6`,
evidence `ev_fee68bde64b3dbdb251c85b550267d1b1b5344e033421c2d80d45070cf7fdf61`)
found **zero embedded PE icon resources** in either sibling: their ribbon glyphs
are external PNG assets in `assets\icons`, copied here under owner permission.
Twelve PowerPoint-side glyphs (`ppt_*.png`) were vendored for the new tabbed
ribbon. Style metrics (`#F3F2F1` ribbon, `#605E5C` group text, Segoe UI 11/10pt)
were re-declared in our own theme; no sibling code/LICENCE was copied.

**Modern tabbed ribbon (2026-11-30, Session 92):** the ribbon now has
Home / Image / View / Text tabs, each building its own command groups below:
Home keeps Clipboard/Selection/Tools/Brushes/Shapes/Size; Image exposes
Crop/Rotate/Flip/Resize/Invert/Properties; View exposes zoom presets, Grid,
Rulers, Ribbon, Full screen, Thumbnail and Print preview; Text is contextual.
Command-bar icons were enlarged (compact 16->20, icon-only 20->24, labelled
24->28 px) using the exact-size source PNGs. Verified with PrintWindow captures
of all four tabs.

**`.paint` project format (2026-12-13, Session 258):** Paint 11.2609.441.0
is installed on DR-WADOOD-HP15, so real samples were made with its
Save as project (1 layer 64x48, 1 layer 32x24, 2 layers) and read back.
Observations: the file is ISOBMFF/HEIF, not a ZIP — `ftyp` major brand
`mif1`, one `meta` box, `mdat`. Each layer is an `unci` item (4x8-bit
components per `pixi`, stream order BGRA verified pixel-exact against the
source PNGs, raw-deflate per `cmpC`=`defl`, `ispe` layer size, `colr`
nclx sRGB, `cmpd` component ids {4,5,6,7} = B,G,R,A). The primary item
(`pitm`) is an `iovl` overlay: `dimg` references in `iref` list the layer
items bottom-to-top; its payload carries the canvas size at offset 10
(BE u16 pair) and one 4-byte (x, y) record per layer after it (Paint
writes full-canvas layers at (0,0)). An `Exif` item (resolution tags)
rides along. Paint's `iloc` carries one extra u16 per item before the
extent count. REA cross-check on the vendored `ProjectFile.dll`
(SHA-256 `68ebd66bf891ef757d180bc8fbdd50c76beb8bfa5a110f065ad697095ab96f8b`):
no `.paint` string and no `iovl`/`unci`/`cmpd`/`iloc` byte patterns
(evidence `ev_0a5990e094c1c9e95a0726692c0352ef139c64d2cc41d5fcdd7ea805ef762355`,
`ev_31fc662efdb19390928ff07b30b2c5bbb311c4bba22307eaf2c827631d9ac5cc`,
`ev_3c713b5728361791544054ef5d9d5a4f753222479eb1ea8b53a438cb4cb26226`,
`ev_32e01d97a641b8aae819c055d5cb9fb2d12b8c312e0bcebf796976d2b96ba89b`,
`ev_1fa140dceea548def931f5e8ab2b70072f47b9fd08bb8c0befb49da66969fc41`)
— the box writing is delegated to the OS HEIF codec, so the format
evidence is the generated samples. Inference: per-layer opacity /
visibility / blend storage was not located in the samples (no field
differed between the opacity-100 samples); the importer therefore uses
Normal/100%/visible and generated layer names (Paint writes empty item
names). Importer: `src/core/paint_import.*`, hand-written inflate,
dual-layout `iloc` parse, 1150 -> 1185 self-test checks.

**Dark-theme colours measured (2026-12-18, Session 263):** Paint 11.2609.441.0 runs on DR-WADOOD-HP15, so the dark-theme tokens were finally measured instead of estimated. Method: `AppsUseLightTheme` set to 0 (registry value backed up and restored), Paint 11 launched, its window brought topmost and screenshotted at 1536x864, region mode colours sampled per UI area, then the registry restored. Measured: command-bar surface `#272727`, app/title/canvas workspace/status background `#202020`, group separator `#3A3A3A`, group label `#CECECE`, status text `#FFFFFF`, zoom-slider track `#9A9A9A`, accent (checked border, slider fill) `#4CC2FF`. A first capture the same evening had a warm cast on every surface (workspace `#291D1A`) and was discarded; the neutral capture matched Fluent dark exactly. Values applied in `src/app/ui_theme.h` (`kDarkTokens`); hover/pressed states, ruler ticks, shadows and disabled text were not captured and remain marked estimates there. Capture images are kept outside the repo (no Microsoft UI artwork is committed).
