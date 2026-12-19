# PaintRebuild — Handoff / Continuation Prompt

**Repo:** `wadoodaref/paint_rebuild` (branch `main`, private)
**Nature:** Native Win32/C++17 faithful rebuild of the Microsoft Paint workflow.
**Rules in force:** `general_rules_read_first_v8.md` (append-only `chat.md`,
one coherent change = one commit + one push, `git fetch` before work and before
every push, regenerate per-machine `GITIGNORED_FILES_<machine>.md` on every
push).

**Next session: read `NEXT_AI_PROMPT.md` first (precise plan, conventions, test-harness tips).**

## Prompt for the next AI (2026-12-13)

> Open the paint_rebuild repository (`wadoodaref/paint_rebuild`, branch `main`) and work through
> "Remaining work" in `PROJECT_PLAN.md`. First read `general_rules_read_first_v8.md`,
> `interrupted.md`, this handoff and the tail of `chat.md`, then `git fetch` and pull. Build and test
> with `build.ps1` and `build\pr_selftest.exe`. These are mostly checks: open the app, try each item,
> fix what is wrong. Keep our icons and the tabbed ribbon. One coherent change = one `chat.md` entry,
> one commit, one push; rebuild the portable after each completed stage. Do not add admin, cloud,
> licence or hardware features. Report plainly what was not verified.

## Current state (2026-12-12 - the plan is complete)

- `main` is the only branch in use. Self-test: 1278 checks, 0 FAIL (MinGW+Wine in the VM, Session 268; MSVC count on DR-WADOOD-HP15 still 1206 until the next Windows build).
- Session 268 (2026-12-19, VM): PSD/PSB expanded (16-bit, ZIP/prediction, layered open with name/opacity/visibility/blend, composite fallback), `.paint` writer (refuses lossy stacks; plain Save still redirects to `.prproj`), `DetectFormat` widened (psd/psb/paint/webp/heif/jfif/dib), batch reads PSD/PSB/`.paint`. Windows checks left: MSVC build, real Photoshop file, Paint 11 opening our `.paint` output.
- Session 263 (2026-12-18, DR-WADOOD-HP15): dark-theme tokens MEASURED from the installed Paint 11 (surface #272727, app/workspace/status #202020, divider #3A3A3A, group text #CECECE, slider track #9A9A9A, accent #4CC2FF); the photo/curves dialogs verified dark; record+replay of resize-to-pixels verified in the app (saved picture 20x10); RAW extension is installed here but no RAW sample exists; `.paint` opacity still needs a person-made sample. Details in `PROJECT_PLAN.md` "Remaining work".
- Session 259 (2026-12-13, DR-WADOOD-HP15): ribbon icons smaller (Paint-measured 20px tools / 24px tall buttons), widths trimmed and View zoom presets folded into one Zoom dropdown, overflow is fit-first with scroll arrows at the end of the icons (browser-tab style, scroll only below 72% fit), and popups/panels/modal dialogs now follow the active theme (token greys instead of hard-coded light; dialog backgrounds via `ui_theme::ThemeBrush`).
- Session 258 (2026-12-13, DR-WADOOD-HP15): `.paint` import done (`src/core/paint_import.*`; Paint 11 is installed here, samples generated with Save as project and verified pixel-exact; HEIF `unci`+deflate layers under an `iovl` primary; per-layer opacity/visibility/blend not decoded — no sample evidence where Paint stores them). Opening a `.paint` is layered like `.prproj`; saving such a document asks for a `.prproj` place instead of overwriting the `.paint` file.
- Sessions 253-256 (2026-12-12, DR-WADOOD-HP15): the step recorder now records Crop and resize-to-pixels (253); the File menu matches Paint 11's (Import to canvas, Fill / Tiled / Centred wallpaper, Image properties) (254); guides are saved with the project in `.prproj` v5 (255); the lossless JPEG end-to-end check was re-run with Pillow present, 0 FAIL (256).
- Plan progress: **P1/P3/P4/P5 done or closed** (see `PROJECT_PLAN.md`); **P2** (FastStone link) is DELAYED by the owner (2026-12-10) and removed from the active plan. Nothing in the plan can be done in this repo without owner input, a person at the screen, or evidence that does not exist here (a RAW codec, measured Paint 11 dark-theme colours).
- Session 250 (2026-12-11): the plugin path was re-verified on this PC (sample DLL loaded, effect 9800 ran, saved pixel = the sample's luma). Session 249: plan boxes closed and stale notes corrected. Session 248: history video export (File > Export history as video..., H.264 MP4 via Media Foundation, `src/app/video_export.*`; encoder and one app export verified by read-back). Session 247: RAW extensions listed in Open (decoding needs the system codec). Session 246: plugin DLLs (`plugins\pr_plugin.h`, `src/app/plugin_host.*`, sample built by `build.ps1`). Selftest 1136 / 0 FAIL.
- Session 245 (2026-12-10, C4-CLINIC): layer-setting redraw measured (~90 ms per opacity tick at 12 MP, masks reused) - P4 item closed; nothing left in-repo that is not blocked on the owner. Selftest 1136 / 0 FAIL.
- Session 241 (2026-12-10, C4-CLINIC): PSD import (Open dialog, flattened picture, `src/core/psd.*`). Selftest 1136 / 0 FAIL.
- Session 240 (2026-12-10, C4-CLINIC): Uncurve page (Image tab > Photo, id 426) straightens the bend of book pages after Fix page; recordable `uncurve` step. P4 curved-page gap closed. Selftest 1124 / 0 FAIL.
- Session 238 (2026-12-10, C4-CLINIC): the step recorder now keeps several recordings (`recordings\recording-<timestamp>.txt`, picker on "Replay recorded steps"); P4 gap closed. Selftest 1109 / 0 FAIL.
- Sessions 224-225 (2026-12-10, DR-WADOOD-HP15): Border now works on layered pictures (the frame ring is painted only on the bottom layer; the slider preview restores every pixel exactly) - P4 item; `build.ps1 -Only corelib` builds `src/core` alone as `pr_core.lib` for the FastStone link (P2b) and was verified; Sharpen / Reduce noise are ~3x faster on a 12 MP photo (the vertical blur pass now walks cache-line-wide column blocks with running sums, and the horizontal pass is split over cores; output proved bit-identical). Measured 12 MP before -> after (min of interleaved runs, loaded PC): Sharpen 4178 -> 1262 ms, Reduce noise 5064 -> 1730 ms. The 71/52 ms figures above are dialog-open timings, not filter times.
- Done: Advanced A1 (photo fixes), A2 (better selections), A3 (retouch), A4 (layers). See `PROJECT_PLAN.md` for
  the next stage. Retouch is untried on a real photo.
- A5 Create: gradient fill, guides + snapping and align done; editable text layers done and tried in the app (create, click the text again to edit). A5 is complete. A6 started: Export with preview done (File menu, Advanced); Batch convert / resize / watermark done (File menu, Advanced); record and replay steps done. A1-A6 are all done; see `PROJECT_PLAN.md` "Later, only if wanted".
- Curves (Advanced, Image tab > Photo) done 2026-12-09; redraw after a layer-setting change reuses the layers below the active one (Session 216).
- Redraw: while painting only the changed area is recomposited (`CompositeCache`) and rescaled
  (`src/core/view_scale.*`). A layer setting change (opacity slider, blend, effects) still redraws everything.
- Open: `.paint` import was done in Session 258; FastStone sharing is delayed by the owner (2026-12-10);
  Windows share sheet: `ShowShareUIForWindow` verified to succeed in a scripted run (Session 228); picking a share target untried; the Text-tab tool-palette icons were looked at (Session 235): they fit their boxes now. The style-mask cache that was uncommitted in `src/core/layer_doc.*` was taken over, rewritten thread-safe and committed (Session 236).
- Older sections below are history.

## Current state (2026-12-05 — Phase 1 + 100% + Advanced mode; rules-compliance sweep)

- **Local branches (all in `~/workspace/paint-rebuild-work/`, `main` untouched at `6b51404e`):**
  - `paint-phase1-2026-12-04` @ `f7f3c4e` — dark theme + Easy rename (`fb5b835`), Magic Select upgrade (`6d4b296`), stickers 16→32 + textures 8→14 (`f7f3c4e`). PUSHED 2026-12-04 to GitHub branch `paint-phase1-2026-12-04`, snapshot `d4a179bb`.
  - `paint-100pct-2026-12-04` @ `cbfce38` — edge-aware RemoveBackground (`2c60946`), hardened `.prproj` loader (`be7ba6d`), keep-diffusion verdict vs Telea (`1abf76d`), open-items docs + `.paint` sniffing + wiring audit (`cbfce38`). **NOT pushed** — local only. Selftest 406 checks, 0 FAIL (Wine64).
  - `paint-advanced-mode-2026-12-05` @ `8cfabc6` (HEAD) — Advanced-mode core (`e0939e0`: layer blend/opacity, `.prproj` v2, dock layout model) + Advanced-mode UI (`8cfabc6`: docked 18-tool palette, Layers/History/Effects docks). PUSHED 2026-12-05 to GitHub branch `paint-advanced-mode-2026-12-05`, snapshot `f3ccde3c`. Selftest 549 checks, 0 FAIL.
- **chat.md now logs every local commit**: sessions 1–190 (main) plus one entry per Phase 1 / 100% / Advanced-mode commit above (appended 2026-12-05 by the sweep; this sweep's own log-commit + snapshot push to `paint-advanced-mode-2026-12-05` is recorded in the sync record, not in a code commit).
- **Still open / blocked:** `.paint` import needs the user's real sample file (Paint 11 11.2508.361.0+, 1- and 2-layer projects); dark-theme token values are Fluent estimates, not measured Paint 11 values; no Windows GUI click-test / MSVC build yet for Phase 1, 100% or Advanced mode (docks not yet clicked on real Windows).
- **Sync record:** `~/workspace/paint-rebuild-work.muse-github-snapshot-sync.json` (Phase 1 + Advanced-mode entries; the 100% branch has no entry because it was never pushed).

## Current state (2026-11-28)
- **Machine note:** MSVC 14.44 (`vcvars64.bat`) is auto-detected and used by
  `build.ps1` on this PC; portable MinGW-w64 remains a staged fallback. Paint 11
  is not installed here, so the vendored read-only `reference/` bundle is the
  local source artifact inventory (no runtime dependency on it).
- **UI fidelity (audited 2026-11-28):** the shell is a hand-built Win32/GDI
  approximation of Paint 11's workflow, *not* a pixel/control-level copy. REA
  evidence for the source UI contract is in `docs/evidence/PAINT_MODULES.md`
  (UI fidelity audit section). Icons now load and labels are not truncated;
  remaining gaps: WinUI3 visuals and exact palette RGBs (Office 16 tokens and
  clipboard icons from the sibling rebuilds were reused in Session 41 with
  owner permission). Custom rotate accepts
  an arbitrary angle (Session 38) and shape outline/fill brush styles are
  implemented (Session 39). Session 73 re-rendered all source SVGs at the exact
  UI sizes (no GDI stretch blur), replaced QAT undo/redo with a genuine Paint
  glyph, added selection resize handles, and fixed text zoom scaling/status
  file size. Sessions 49–56 added the Paint-style title bar,
   canvas scrollbars, transparent-selection toggle, contextual Text tab with
   font/style/opaque controls, command enablement, drag-to-move selection and
   in-place text editor colors. Sessions 58–60 re-declared measured Windows-app
   tokens and the Segoe UI/ClearType font manager from sibling WordRebuild v2
   (`word_theme.h`) in our own `ui_theme.h` — no sibling code/assets linked. Sessions 62–70 added REA evidence for
    Word/PowerPoint/MSO, more polished sibling glyphs, rounded window corners +
    Mica, Fluent gradients, a Home/View ribbon, custom menu bar with accented
    File tab, tooltips and DPI awareness. UI work is complete within the native
    Win32/GDI scope.
- Stages 0–8 DONE and verified, plus UI & module fidelity passes: scaffold,
  rules v7, REA evidence map, core `Image`/attributes/geometry, 20 auto-shapes
  (including `RightTriangle`), operation stock with undo/redo, full
  `CPaintTool` set (`CBezierTool` 3-step Curve, `CPaintPolygonTool`,
  `FreeFormSelectionTool`, 9 differentiated brush presets with opacity
  blending), native BMP + WIC codecs, layered project + system `CF_DIB`
  clipboard, Paint 11 Win32 shell (dynamic command bar, 8×3 shape gallery,
  selectable Color 1/2, responsive draggable Size/Opacity/Zoom sliders,
  margin rulers, centered/pannable canvas), modal `Segoe UI` dialogs, and
  autorecovery. `pr_selftest.exe`: 176 checks, 0 FAIL. Sessions 72-119 added
  REA-backed workflow fidelity, exact-size source icons, narrow-window layout
  scaling, portable builds, modern tabbed ribbon, fast canvas DIB cache
  (revision-keyed, premultiplied alpha, 1:1 BitBlt/HALFTONE zoom), file
  browse/prefetch (PgDn/PgUp), lossless unchanged-save byte copy, baseline
  DCT-domain JPEG lossless crop/transform with WIC save fixes, MRU recent files,
  aspect-ratio selection presets, canvas-only resize, and image effects/filters
  (Grayscale, Sepia, Brightness/Contrast, Blur, Sharpen, Pixelate, Auto Contrast,
  Posterize, Edge Detect, Emboss, Black & White).
- Explicitly out of scope by user instruction: copied licence/NOTICE files and
  cloud/AI/provenance/telemetry modules (observed in REA, never implemented).
- MSVC 14.44 auto-detected from
  `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\...\vcvars64.bat`;
  portable MinGW-w64 staged at `G:\PROJECTS\.toolchain\mingw64` as fallback.
- Remote `wadoodaref/paint_rebuild` created (private).

## Verified local facts (this machine, 2026-11-27)
- Paint reference apps installed (read-only REA evidence sources):
  - `Microsoft.Paint_11.2609.441.0_x64__8wekyb3d8bbwe` (new Paint)
  - `Microsoft.MSPaint_6.2410.13017.0_x64__8wekyb3d8bbwe` (classic-style Paint)
  under `C:\Program Files\WindowsApps\...`
- GitHub credential stored in Windows Credential Manager (`git:https://github.com`);
  do not hardcode it.
- No MSVC or MinGW detected on PATH at project start; `build.ps1` auto-detects
  both and accepts `PR_MINGW_GXX` / `PR_VCVARS` overrides.

## Build & verify
```powershell
powershell -ExecutionPolicy Bypass -File build.ps1   # builds selftest + app
build\pr_selftest.exe                                # 176 checks, 0 FAIL
build\paintrebuild.exe                              # GUI smoke verified
powershell -ExecutionPolicy Bypass -File run.ps1
```

## Final state / remaining backlog
- Stages 0–8 complete and pushed; stage 8 verification and the Sessions 49–56
  fidelity passes are logged in `PROJECT_PLAN.md` and `chat.md`.
- Done in the latest stage: system clipboard `CF_DIB` bridge and real modal
  Attributes / Stretch-Skew / Flip-Rotate / Edit Colors dialogs.
- Autorecovery is now implemented (60s snapshot, startup recovery prompt,
  cleanup on save/close) — the `RestartRecovery.dll` analog is complete.
- All 8 planned stages are complete; text now renders into the image via an
  in-place Edit control + GDI DIB commit.
- The `PaintUI.winmd` type list was inventoried via the REA CLI on the vendored
  bundle (588 types; evidence `ev_87e30a63...`). UI labels, 19 auto-shapes, nine
  brush presets, ribbon, rulers, status-bar controls, wallpaper, full screen,
  thumbnail, print/preview, exact palette and canvas context menu are all
  implemented. Planned workflow is complete (100%); only evidence-only details
  remain: palette hex literals are not present in the artifacts (documented
  inference) and numeric command IDs/CIL behaviour were not inspected.
- **Offline reference bundle** (no search needed on another PC):
  `reference/paint-11.2609.441.0/` — 11 verified core artifacts + `manifest.json`.
  Verify with `tools\rea\verify_reference.ps1`, list REA calls with
  `tools\rea\inspect_local_reference.ps1`. Cloud/AI modules, licence files and
  assets are deliberately excluded; these files are read-only evidence only.
- REA locator for this machine: `tools\rea\locate_paint.ps1 -Json`.

- **Completion:** all planned stages and documented REA-mapped modules are finished; remaining differences from Paint 11 are WinUI3/GDI visual limits and evidence-only unknowns (exact palette RGB literals and numeric command IDs), recorded as such in `docs/evidence/PAINT_MODULES.md`.
- **Session 102 (JPEG lossless):** baseline DCT-domain lossless crop/transform in `src/core/jpeg_lossless.cpp` (SOF0 Huffman, MCU-aligned crop, coefficient-preserving; MCU-edge decode upsampling difference is expected jpegtran behavior). WIC save fixed to container-format GUIDs and pre-initialize JPEG quality.
- **Sessions 120-122 (engine / modes / viewer):** `src/core/edit_recipe.*` (non-destructive lossless geometry chain; `ApplyRecipeToJpeg` = DCT crop+transform), `src/core/feature_registry.*` (Standard/Advanced modes; add advanced features by `Register()` only), fixed JPEG 90/270 + partial-MCU bugs in `jpeg_lossless.cpp`, `SaveDocumentTo()` in `main.cpp` (single writer, lossless JPEG path), IrfanView-style full-screen **View mode** (double-click canvas / View menu; Esc or double-click returns to edit mode), bidirectional non-blocking prefetch. End-to-end WIC proof: `tools\verify_lossless.ps1`. Known limits: lossless JPEG transform of images whose size is not a multiple of the MCU falls back to a normal encode; progressive/arithmetic JPEG and 4:2:2 rotation fall back too.

- **Sessions 123-138 (Paint 3D 2D features, UI scale, lossless gaps):** Magic Select; Spray can + Pixel pen brushes; Home-tab Stickers (16 GDI+ vector stickers in `src/app/stickers.*`, size choice saved in `%LOCALAPPDATA%\PaintRebuild\mode.txt`, dropped at the view centre via `StartFloatingPaste(image, origin)`); DPI-scaled UI sizes, raised bordered active tab, trimmed/bicubic-scaled icons (`DrawIconFilled`, `aa_draw.*`). Lossless JPEG engine gaps closed: ask-to-trim for partial edge blocks (`MaybeTrimPartialMcu`), EXIF orientation (upright on open, raw base + orientation recipe state, tag reset on lossless save), progressive (SOF2) decode written back as baseline with standard tables, restart-interval (DRI) sources, 4:2:2/4:4:0 rotation, and the DQT transpose on 90/270. `pr_selftest.exe`: 235 checks; `tools\verify_lossless.ps1` (needs Pillow for the progressive/restart/subsampling sources): 10 sets, 0 FAIL.
- **Sessions 150-157:** Layers, Adjust sliders + 12 filter presets, selection-aware rotate/flip, texture brush + picture stamps, text effects, and (157) My stickers library (create from selection / file, stored in `%LOCALAPPDATA%\PaintRebuild\stickers`).
- **Sessions 177-178:** History panel (ribbon button, command 9900; id 881 is taken by the layer-select range 850-913) and editable shapes (CRectTool stays live after the drag: move, 8 resize handles, Enter / click away / any command commits as one undo step; no rotate handle yet).
- **Sessions 158-167:** fill with texture, texture swatches, Sketch / Oil paint / Remove background, effects on selections (rect, free-form, magic), coloured ribbon and Paint 3D brush icons, Brushes icon-grid popup; (167) layered `.prproj` with non-ANSI (Arabic) file names fixed. Selftest 285 checks.
- **Session 168:** free-rotation handle on selections/pasted objects/stickers (Shift = 15 degrees); floating objects stay floating after a move or turn; build uses `/utf-8`. Selftest 293 checks.
- **Session 169:** layered canvas enlarge / skew / custom rotate / stretch / paste-grow fill fixed (upper layers stay see-through); free-form selections move only the drawn shape; Rotate and Flip dialog layout fixed. Selftest 298 checks.
- **Session 170:** magic selections can be dragged, rotated and flipped; Delete / Cut / Copy of a floating object act on the object only.
- **Known remaining limits:** arithmetic-coded and 12-bit JPEGs fall back to a normal encode; stickers: Stickers dropdown arms a sticker and the next canvas click places it (Esc cancels; command 9500+n still places at the view centre).

- **Sessions 171-173 (2026-12-03, C4-CLINIC, MinGW):** MinGW builds link statically (no pthread DLL; the dynamic build did not start here); autorecovery snapshots every dirty tab with all layers as `.prproj`; plain (no-effect) text and the opaque text box no longer come out transparent, and centred / right-aligned effect text is no longer cut off. Selftest 298 checks.
- **Not yet tried in the real app:** Add sticker from file, brush-grid texture and fill submenus, free-form float handle rotation, 
- **Session 186:** drop-downs use `icon_menu.cpp` (`PanelMenu`); the old Menu button is gone, replaced by an Edit ribbon tab. Panels beyond Outline, the Edit-tab actions and sub-menu panels are untested by eye.
- **Session 187:** File, right-click, Select, Aspect ratio, Effects and texture sub-menu panels plus Edit-tab Select all / Clear image / Undo tried in the real app; recent-file paths are shortened in the middle. Still untried: Edit-tab Copy merged, Invert selection, Paste from, Copy to, Advanced mode, View mode, About; tighter rows on very tall lists. Selftest 318 checks.
- **Session 188:** rest of the Edit tab tried; Select all / Invert selection now commit a moved selection first. Still untried: applying Aspect ratio / Effects panel entries, Invert selection on free-form and magic selections.
- **Session 189:** free-form / magic Invert selection and locked-aspect overflow fixed; Aspect ratio and Effects panel entries, dialog cancel and tight long panels tried. Open: a panel occasionally failed to appear under posted test clicks (cause unknown). Selftest 324 checks.
- **Session 190:** File / Select panel icons added; the occasional missing panel in tests was focus theft by other windows (not an app bug). Free-form rotate and Add sticker from file tried; the earlier "not yet tried" and View-tab label notes are closed. Selftest 324 checks.
- **Harness tip:** the PowerShell GUI test harness must call SetProcessDPIAware() first, otherwise cross-process mouse coordinates are scaled by the display factor (session 185). Transparent-canvas edge fill is verified.
- **Session 174:** the Save / Undo / Redo / Cut / Copy / Paste ribbon icons are coloured vector drawings (`src/app/color_icons.*`). Rotate, Flip, Size and Edit colours are still one-colour.
- **Session 175:** all ribbon tabs use coloured icons (`color_icons.cpp`; shape gallery tinted in `icons.cpp`). Open: truncated labels on the View tab, Rotate (Home) and Tolerance.



