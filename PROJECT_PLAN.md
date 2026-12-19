# PROJECT_PLAN.md — PaintRebuild (native Win32 / C++17)

Guiding rule (same family as the sibling Word rebuild): **same technology as the
original** — native Win32 + GDI/GDI+ on Windows, no cross-platform UI toolkit.
Microsoft Paint is the functional/behavioral reference. REA/MCP findings are
recorded in `docs/evidence/` and used as evidence, never as copied code.

## Stages (smallest high-yield unit first; each stage builds, logs, commits, pushes)

| Stage | Target | Acceptance criteria | Status |
|---|---|---|---|
| 0 | Scaffold + rules + toolchain + selftest harness | `build.ps1` runs, `pr_selftest.exe` prints 0 FAIL, `run.ps1` works; push | DONE |
| 1 | Core: `Point/Size/Rect/Color`, `Image` (ARGB pixels, blit/clear/fill, crop/resize/rotate/flip/skew/invert), `CAttributeStore`, `IPaintListener` | headless pixel tests pass; no Win32 UI dependency | DONE |
| 2 | `Operation` stock + undo/redo + dirty tracking (BasePaint operation split) | selftest: N edits, undo/redo restores exact pixels | DONE |
| 3 | `CPaintTool`-style tools: pencil, brush, airbrush, eraser, flood fill, pick colour, line, rect/auto-shape, selection, zoom | selftest verifies pixel geometry and per-tool attributes | DONE |
| 4 | Codecs (`ImageProcessing` analog): native BMP, WIC/GDI+ PNG/JPEG | round-trip selftest (write → read → identical pixels) | DONE (BMP + WIC) |
| 5 | `ProjectFile` analog: layers + document persistence, selection/clipboard | selftest covers layers, selection and transforms | DONE |
| 6 | Win32 shell (`PaintUI` analog): window, tool box, color box, canvas, status bar, menus | app builds and launches; tools respond to mouse | DONE |
| 7 | Paint dialogs + fidelity pass from REA evidence | Attributes, Edit Colors, Stretch/Skew, Flip/Rotate, Text, Zoom, recovery | DONE — dialogs, system clipboard, autorecovery and in-place text rendering implemented |
| 8 | Final verification + handoff | zero warnings/errors, full selftest, GUI smoke, all stages pushed | DONE |

Stage/module names follow the **observed** shipped module map in
`docs/evidence/PAINT_MODULES.md` (REA evidence IDs included there):
`PaintTools.dll` → tool classes + `CPaintTool`; `BasePaint.dll` → `Image`,
operations, `CAttributeStore`, shape factory, utilities; `ImageProcessing.dll`
→ codec layer; `ProjectFile.dll` → layered project; `RestartRecovery.dll` →
autorecovery. We reimplement these boundaries in fresh C++, not copy them.

## Non-goals (deliberate, user 2026-11-27)
- No copying of Microsoft binaries, icons, strings or source **into the
  application or its build**. The separate `reference/paint-11.2609.441.0/`
  folder holds read-only REA evidence copies (no cloud/AI modules, no licence
  files, no assets) so other PCs need not search; those files are never linked,
  loaded or shipped by `paintrebuild.exe`.
- **No copied license/NOTICE files from sibling projects.** The shared rules v7
  file is carried deliberately; nothing else is copied from another repo.
- **No cloud / AI / provenance / telemetry modules.** REA observed
  `AIServices.dll`, `AIStore.dll`, `PaintAIManager.dll`, `AIServicesCS.dll`,
  `c2pa_c.dll`, `Watermarker.dll`, `ProvenanceHelper.dll`, `AIStore` and
  generative-fill/telemetry exports; they remain evidence observations only and
  are **not** reimplemented, linked or copied here.
- No runtime dependency on any installed Paint app; REA artifacts are read-only
  evidence used on the development machine only.
- No cross-platform toolkit.
- History video export: **DONE 2026-12-11** (File > Export history as video..., H.264 MP4 via Media Foundation, `src/app/video_export.*`). The earlier non-goal was reversed by the owner ("proceed all").
- **No WinUI3 pixel fidelity.** Rounded corners, animations and exact WinUI3
  typography are a documented Win32/GDI limit (`docs/evidence/PAINT_MODULES.md`);
  recorded as won't-fix, not a gap (2026-12-04).

## REA evidence workflow (user-approved, 2026-11-27)
1. Locate the installed Paint artifact per rules v7 §8 (verify the exact file
   on this machine; record version from the artifact).
2. Use REA/MCP (`inspect_pe_imports`, `inspect_pe_resources`,
   `inspect_managed_artifact`, and native decompilation where useful) to map
   commands, tools and workflow.
3. Write observations (with evidence IDs) in `docs/evidence/`; separate
   observations from inferences and record unknowns.
4. Implement the behavior fresh in C++ and verify with headless tests/app.

## Verification log
- 2026-11-27: Stages 0–3 built with MSVC 14.44: 0 warnings, 0 errors;
  `pr_selftest.exe` 72/72 checks passing; foundation tranche committed+pushed.
- 2026-11-27: Stage 4 BMP round-trip added; 79/79 checks passing, committed and
  pushed.
- 2026-11-27: Stage 5 layered project + clipboard added; 93/93 checks passing,
  committed and pushed.
- 2026-11-27: Stage 6 Win32 shell + WIC codecs added; both targets build with
  0 warnings/0 errors, selftest 93/93, GUI smoke launched successfully.
- 2026-11-27 (final): `run.ps1` rebuilt both targets clean, 93/93 checks, GUI
  smoke OK; REA locator tool verified against installed Paint artifacts.
- 2026-11-27 (fidelity): system CF_DIB clipboard bridge and modal
  Stretch/Skew, Flip/Rotate, Attributes and Edit Colors dialogs added; both
  targets still build with 0 warnings/0 errors, 93/93 checks, GUI smoke OK.
- 2026-11-27 (autorecovery): 60s dirty-image BMP snapshot + `.info`, startup
  recovery prompt, cleanup on save/close; build clean, 93/93, GUI smoke OK.
- 2026-11-27 (text): in-place Edit control + GDI DIB text commit as an undoable
  operation; all 8 stages complete, build clean, 93/93, GUI smoke OK.
- 2026-11-27 (UI from source): 19 REA-observed auto-shapes + source-aligned
  tool labels; build clean, selftest 100/100, GUI smoke OK.
- 2026-11-27 (UI from source 2): nine brush presets + clickable brush-size and
  zoom controls; build clean, selftest 100/100, GUI smoke OK.
- 2026-11-27 (UI from source 3): top command ribbon and optional rulers with
  pixel ticks; build clean, selftest 100/100, GUI smoke OK.
- 2026-11-27 (workflow complete): wallpaper, full screen, thumbnail, GDI print
  + print preview, exact 28-colour palette and canvas context menu added;
  build clean, selftest 103/103, GUI smoke OK. Planned workflow: 100%.
- 2026-11-27 (exact UI pass): rebuilt Win32 shell to Paint 11 command-bar layout
  observed via UIA (Selection/Image/Tools/Brushes/Shapes/Size/Colors groups,
  left Size/Opacity sliders, bottom status bar with zoom controls); 49 source
  icons with alpha blending; build clean, selftest 103/103, GUI smoke OK.
- 2026-11-28 (fidelity 49–56): Paint-style title bar, Win32 scrollbars,
  transparent-selection toggle with paste keying, contextual Text tab with
  font/size/B-I-U-S/opaque controls, selection-aware command enablement,
  drag-to-move selection with undo, and in-place text editor colors. Build clean
  (MSVC 14.44, 0 warnings/0 errors), selftest 117/117, GUI smoke OK on every
  stage. Stages 0–8 and all documented fidelity modules are complete.
- 2026-11-28 (sibling Windows-app styling): WordRebuild v2 `word_theme.h`
  tokens and font manager were re-declared in `src/app/ui_theme.h` (checked
  #CDE4FF, card border #E1E1E1, status/ruler ink, workspace #E8E8E8, two-step
  shadow, shared Segoe UI/ClearType fonts). Build clean, selftest 117/117,
  GUI smoke OK; pushed in Sessions 58–60.
- 2026-11-29 (UI completion): REA pass on native Word/PowerPoint/MSO.DLL,
  polished sibling Word glyphs, Win11 DWM rounded corners + Mica, Fluent
  gradients, Home/View ribbon tabs, custom menu bar with accented File tab,
  polished undo/redo icons, rounded tabs, larger captions, command tooltips and
  per-monitor DPI awareness were added in Sessions 62–70. Build clean
  (0 warnings/0 errors), selftest 117/117, GUI smoke OK on every stage. All
  achievable native Win32/GDI UI fidelity work is complete.
- 2026-11-29 (workflow fidelity 72–82): pulled and continued from the shared
  remote: corrected dirty tracking, recovery cleanup, Cut/Copy selection gating,
  inverted (mask-style) selection, tolerance slider, Image Properties units /
  resolution, Page setup, exact-size SVG/dial icons, narrow-window layout,
  portable build, an MSVC page-setup fix, text alignment and polygon-accurate
  free-form selection masking. Build clean (0 warnings/0 errors), selftest
  142/142, GUI smoke OK.

## Product goal (user, 2026-12-08)
1. **Simple mode:** a rebuild of Paint with all its features, plus the 2D features of Paint 3D.
2. **Advanced mode:** added on top of Simple mode.
3. **Later:** share features both ways with `faststone_rebuild` (delayed by the owner 2026-12-10; not in the active plan).

### Open gaps (checked against `screenshot/source/` and the code on 2026-12-08)
Simple mode, Paint:
- Layout: **keep the tabbed ribbon** (user, 2026-12-08: it is more modern). Add missing features into it; do not copy Paint 11's menu bar.
- [x] Brushes: separate Calligraphy brush and Calligraphy pen (2026-12-08; nib angles from classic Paint, not measured).
- Shapes stay inline in the ribbon (keep the ribbon).
- [x] Remove background button ("Cutout") in the Image group; it keys on the most common border colour with an edge-aware trim (no AI), unlike Paint's AI version.
- [x] Ctrl+R for rulers; theme "Use system"; "Automatically hide toolbar" (View tab, "Auto-hide").
- [x] File menu: Save as project; Share (MSVC build; the share sheet was opened in a scripted test, Session 228; picking a share target is still untried).
- [x] Hand tool (H, Space+drag, middle-button drag) to move a zoomed picture.
- [x] Zoom out below 100% (12.5% to 1600%, Fit to window, large pictures open fitted).

Simple mode, Paint 3D (2D):
- [x] Rotate handle on editable shapes (Shift snaps to 15 degrees).
- [x] History video export (File > Export history as video..., Advanced, MP4 through Media Foundation; Session 248 - the owner's "proceed all" lifted the earlier non-goal).

Not planned: Copilot / AI items (see Non-goals).

## Remaining work (added 2026-12-13, after Session 259)

Excluded: admin, cloud, licence and hardware items. FastStone sharing stays delayed by the owner.

- [x] PSD/PSB depth, compression and layers, and a `.paint` writer (Session 268): PSD and PSB,
      8/16-bit, raw/RLE/ZIP/ZIP-with-prediction, layered open with name/opacity/visibility/blend;
      `.paint` writing in the import layout, refusing stacks it cannot represent without loss.
      Still to verify on Windows: a real Photoshop file, and Paint 11 opening our `.paint` output.
- [ ] `.paint` layer opacity, visibility and blend mode: not decoded. Needs a sample saved from
      Paint 11 with these set (Paint 11 is on DR-WADOOD-HP15). A scripted attempt to set the
      Layers-panel opacity failed: Paint's WinUI UI Automation is unstable (the toggle exposes
      different patterns between runs), so a person at the screen has to save that sample.
- [x] View > Zoom dropdown and end-of-icons scroll arrows: the Zoom dropdown is on the View tab
      (command 506). Record and replay of resize-to-pixels was verified in the running app by posted
      messages (Session 263: recorded `resizepx 20 10`, changed the picture after recording stopped,
      replayed, saved -> 20x10). The Zoom dropdown is on the View tab
      (command 506). Still real-mouse items: the Zoom dropdown click, the scroll arrows in a
      very small window, Crop recording, guides kept after save and reopen.
      `.paint` layers opened (Layer 1 + Layer 2 in the Layers panel) and the save redirect
      verified (Save on a .paint opens the Save dialog, sample file untouched) - Session 263.
- [x] Photo and Curves dialogs in dark theme: captured (Session 263) - dark background and light text;
      system trackbar/combobox faces stay light (Win32 common controls), the Levels histogram is drawn
      on the dark surface with an accent bar colour.
- [ ] Try the retouch tools on a real photo, and send a picture to a target from the Windows share sheet.
- [x] Dark-theme colours measured from Paint 11 (Session 263; see `src/app/ui_theme.h` and
      `docs/evidence/PAINT_MODULES.md`). Estimate-only fields are marked there.
- [ ] RAW decoding: the Microsoft RAW Image Extension 2.5.49 IS installed on DR-WADOOD-HP15, but no RAW
      sample file exists on this PC (searched 2026-12-18), so decoding is still untested end to end.

## Advanced mode plan (proposed 2026-12-08; A1 done the same day)

Already there: docked tool palette; Layers, History and Effects panels; blend modes
and layer opacity; layered `.prproj`; adjustment sliders and filter presets; Magic
Select with refine brushes; corner-colour background removal; lossless JPEG engine.

Ideas come from Paint.NET (simplicity, effects menu), GIMP (selection and clone
tools), Photoshop/Photopea (masks, adjustment layers) and darktable-style
non-destructive editing. Behaviour only; no code or assets are copied.

Easy-to-use rules for every stage:
- Simple mode stays as it is; new controls appear only in Advanced mode.
- Same ribbon. A new feature gets one button with a plain name and a tooltip.
- Every adjustment has live preview, Reset, and Before/After.
- Nothing alters original pixels unless the user chooses "Apply".

| Stage | Features | Why first / notes |
|---|---|---|
| A1 Photo fixes (DONE) | Auto-fix; Levels with histogram; Hue/Saturation; Straighten; Crop to fixed ratios; Fix page (4-corner perspective, added on request). Curved pages: Uncurve page added 2026-12-10 (Session 240) | Most used on real photos; mostly pixel maths in `src/core`, so FastStone can use it |
| A2 Better selections (DONE 2026-12-09) | Add/subtract/intersect; Feather; Grow/Shrink; Smooth edge; save and load a selection (greyscale PNG) | Select drop-down, Advanced mode only; 8-bit mask in `src/core/selection_mask.*` |
| A3 Retouch (DONE 2026-12-09) | Clone stamp; Spot heal; Red-eye; Blur/Sharpen/Lighten/Darken brushes | Image tab > Retouch; maths in `src/core/retouch.*`; offline, no AI |
| A4 Layers (DONE 2026-12-09) | Layer masks; adjustment layers; drop shadow, outline and glow; groups; 14 blend modes | Layers dock > Blend / Options; `.prproj` v3 (v1/v2 still open; v2 written when nothing new is used) |
| A5 Create (DONE 2026-12-09) | Gradient fill (DONE 2026-12-09: Image tab > Gradient, linear/radial/reflected, limited by a selection, `src/core/gradient.*`); editable text layers (done 2026-12-09, Text tab > Text layers, `src/core/text_layer.*`, .prproj v4; tried in the app: create, click again to edit); guides + snapping (DONE 2026-12-09: View tab > Snap / Clear guides, drag from a rulers, `src/core/guides.*`); align (DONE 2026-12-09: Image tab > Align, active layer to an edge or centre, `src/core/align.*`); perspective crop (exists as Fix page, A1) | |
| A6 Output and batch (DONE 2026-12-09) | Export dialog with size/quality preview (DONE 2026-12-09: File > Export with preview..., `src/app/export_dialog.*`, `src/core/export_options.*`); batch convert / resize / watermark (DONE 2026-12-09: File > Batch convert / resize..., `src/app/batch_win.*`, `src/core/batch.*`; JPEG in/out with no change is copied byte for byte; nothing overwritten); record and replay steps (DONE 2026-12-09: File > Record steps / Replay recorded steps / Recorded steps..., `src/core/steps.*`, saved to `%LOCALAPPDATA%\PaintRebuild\steps.txt`, option "Apply my recorded steps first" in the batch window) | Shared with FastStone; keeps lossless JPEG paths where possible |

Curves: DONE 2026-12-09 (Image tab > Photo > Curves, `src/core/curves.*`, `src/app/curves_dialog.*`; drag a line, per-colour curves, quick fixes, Show original, Reset; recorded as a step).

Sharpen and Reduce noise: DONE 2026-12-09 (Image tab > Detail, `src/core/detail.*`; unsharp mask with amount / radius / threshold; edge-keeping grain smoothing; both recordable). About 3x faster on a 12 MP photo since 2026-12-10 (column-blocked vertical blur pass, horizontal pass split over cores; output bit-identical).

Border: DONE 2026-12-09 (Image tab > Create > Border; FastStone's Add border idea; `src/core/border.*`). Also works on layered pictures since 2026-12-10 (the ring is painted only on the bottom layer; the preview restores exactly).

Frame mask, Lens and Bump map: DONE 2026-12-09 (Image tab > Create; `src/core/frame_mask.*`, `lens.*`, `bump_map.*`; recordable as steps).

Motion blur, Zoom blur, Add noise and Lighting: DONE 2026-12-10 (Effects dock / Effects menu, Advanced; `src/core/stylize.*`; registry-only, so no ribbon change).

Later, only if wanted: (none left) RAW opening is offered in Open (decoding needs the system RAW codec); plugins are done (2026-12-10, ``plugins\pr_plugin.h``); history video export is done (2026-12-11). Layer-setting redraw: measured 2026-12-10 (Session 245) at about 90 ms per opacity tick on a 12 MP styled layer; style masks are reused - closed. PSD import: DONE 2026-12-10 (Session 241, flattened picture), expanded Session 268 (`src/core/psd.*`, PSD+PSB, 8/16-bit, raw/RLE/ZIP/prediction, layered open). `.paint` import: DONE 2026-12-13 (Session 258, HEIF layered project); `.paint` writer added Session 268 (`src/core/paint_import.*`; per-layer opacity/visibility/blend still not decoded or written, no sample evidence for where Paint stores them).

### Sharing with FastStone (DELAYED by the owner 2026-12-10; not in the active plan)
Kept here only as a note for when it is resumed:
- `src/core/` includes no `windows.h`, so it can become a library both apps link (`build.ps1 -Only corelib`).
- Resume step: point FastStone's "Edit with External Program" Paint entry (`mspaint.exe`) at `PaintRebuild.exe`.
- Later: a GDI+ bitmap <-> `pr::Image` adapter in FastStone.





