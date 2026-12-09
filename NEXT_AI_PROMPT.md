# Prompt and plan for the next AI session — PaintRebuild

Written 2026-12-09 (end of Session 219). Paste the "Prompt" section to the next AI, or just
point it at this file. This file is a snapshot; `HANDOFF_CONTINUATION_PROMPT.md` stays the
authoritative state and `chat.md` the log.

## Prompt

You continue the **PaintRebuild** project: a native Win32 / C++17 rebuild of Microsoft Paint,
in `G:\PROJECTS\Pic editors\paint_rebuild` (other PCs: wherever the repo is cloned; branch
`main` only, remote `wadoodaref/paint_rebuild`, private).

Owner's goal (stated 2026-12-08, re-confirmed 2026-12-09: Paint is the MAIN project):
1. **Simple mode** = every Paint feature plus the 2D features of Paint 3D.
2. **Advanced mode** on top of it, **easy to use** (one plainly named button + tooltip per
   feature, live preview, Reset, Show original, one undo step).
3. **Later** share features both ways with the FastStone rebuild (`G:\PROJECTS\faststone_rebuild`).

The owner allows Paint.NET, GIMP, PhotoDemon, LazPaint, Pinta, FastStone etc. (portable apps in
`G:\Portable apps\PortableApps`, FastStone as well) **as behaviour references**. Never copy their code,
icons or assets; write the maths fresh. Keep the tabbed ribbon (owner finds it more modern than
Paint 11's menus). No cloud / AI / telemetry modules, no Microsoft files in the app.

### Do first, in this order
1. Read `general_rules_read_first_v8.md` completely and obey it. Key points: `git fetch` and pull before
   anything and again before each push; check `interrupted.md` (must be empty now; leave the file
   present but empty); one coherent change = one `chat.md` entry (append at the bottom, newest last) +
   one commit + one push to `main`; zero build warnings; regenerate
   `GITIGNORED_FILES_<COMPUTERNAME>.md` on every push (gitignored, never commit it); portable
   builds go to `<main projects folder>\1output\paint_rebuild\` (on the owner's PC `G:\PROJECTS\1output\...`).
2. Read the tail of `chat.md` (Sessions 201-219), `HANDOFF_CONTINUATION_PROMPT.md`, `PROJECT_PLAN.md`
   ("Open gaps", "Advanced mode plan").
3. Build and test: `powershell -ExecutionPolicy Bypass -File run.ps1` (or `build.ps1`, then
   `build\pr_selftest.exe`). Expected now: **1061 checks, 0 FAIL**, 0 warnings (MSVC 14.44 is auto-found;
   MinGW is only a fallback).

### Current state (end of Session 219, commit `2f62efc`)
- Simple mode: all items of the 2026-12-08 gap list done except "history video export" (listed as a
  non-goal; ask the owner before doing it).
- Advanced mode A1-A6 done (photo fixes, selections, retouch, layers, create, output/batch/record steps)
  plus, this session: **Curves** (Session 217), **Sharpen** and **Reduce noise** (218), **Border** (219),
  faster redraw after a layer setting change (216).
- Old open bug fixed in 215 (icon-only buttons drew icons larger than the box) but not looked at on screen.
- Estimated progress: Simple ~95 %, Advanced ~85 %, FastStone sharing ~10 %.

### Plan (do in this order; each item = its own chat.md entry + commit + push)
**P1. Real-use pass (highest value, nothing new to build).** Everything so far was tested with posted
messages on synthetic pictures. Open 3-5 real photos (Windows stock pictures or the owner's) and try:
Auto fix, Levels, **Curves** (drag, colour tabs, Quick fix list, Cancel), **Sharpen**, **Reduce noise**,
**Border**, Retouch brushes (clone, spot heal, red-eye), selections (feather/grow), layers with
masks/adjustments/effects, text layers, Export with preview, Batch with recorded steps. Look at the
screen (screenshots), note and fix: wrong look, cut-off labels, slow spots, crashes. Specifically check
the **glyphs** of the new buttons (Curves, Sharpen, Reduce noise, Border use Segoe MDL2 codes in
`src/app/icons.cpp` that were never looked at: 0xE9D2, 0xE890, 0xE9F9, 0xE739) and the **Detail**
group and Photo group width at small window sizes. Time Reduce noise / Sharpen on a 12 MP photo; if
slower than ~1 s, split rows over cores like `Image::OilPaint` does.
**P2. FastStone link (owner's stated "later" goal).** (a) Point FastStone's "Edit with external
program" Paint entry at `PaintRebuild.exe` (look in `G:\PROJECTS\faststone_rebuild`, `PROJECT_PLAN.md`
and its `App\FSViewer` sources; do not break that project's own rules; ask before pushing there).
(b) Make `src/core` buildable as a library (it has no `windows.h`; keep it that way; check that
`src/core` still includes nothing from `src/app`). (c) A GDI+ bitmap <-> `pr::Image` adapter on the
FastStone side, and show which FastStone features are worth porting here (Frame mask, Lens, Bump map,
Lighting) and which of ours FastStone lacks (Curves, Sharpen/Reduce noise, Border, layers, retouch).
**P3. Remaining easy Advanced features from the FastStone/Paint.NET comparison:** Frame mask, Lens
(bulge), Bump map; Paint.NET extras such as motion/zoom blur, add noise, vignette controls. Pattern to
copy: `src/core/detail.*` + `RunPhotoSliders` in `src/app/main.cpp` + `StepKind` in `src/core/steps.*`.
**P4. Known smaller gaps:** layer-setting redraw still recomputes shadow/glow of the active layer;
Remove background keys on the corner colour only; `.paint` import needs a sample from the owner;
Windows share sheet never opened in a test; dark-theme colours are estimates; Border is disabled for
multi-layer pictures; the step recorder keeps one recording only; Fix page does not do curved pages.
**P5. "Only if wanted" (ask first):** RAW opening, PSD import, plugins, history video export.

### How features are built here (follow the pattern)
- Maths in `src/core/*.cpp` (no Win32, no UI), tested in `src/tests/selftest.cpp` (`CHECK(...)`; add a
  `TestXxx()` and call it from the list near the end of the file; compare cached/fast paths against
  the simple path pixel for pixel).
- Slider-style tools: `RunPhotoSliders(...)` in `src/app/main.cpp` (shows `photo_dialog.*`, restores the
  picture on Cancel, one undo step on OK, applies only inside a selection via `SelectionAwareEffect`).
  Custom windows (Curves): see `src/app/curves_dialog.*`.
- Ribbon button: `addBtn(x, y, w, h, commandId, L"Label", "glyph.png", ...)` in the Image tab block
  (`tab == 1`, Advanced part) of `src/app/main.cpp`; tooltip in the `case <id>: return L"..."` list;
  handler in `DoPhotoCommand` / `DoCommand`; glyph codes in `src/app/icons.cpp` (`kGlyphIcons`).
  Command ids used by the photo area: 430-439, 440-448 (crop ratios), 449, 479 (retouch), 487
  (gradient), 493-496 (guides, align, border). **Check with grep before taking a new id.**
- Whole-picture steps that can be recorded and replayed: `StepKind` + `kNames` + `ApplyStep` +
  `DescribeStep` in `src/core/steps.*`. A step is a list of integers; the text reader rejects any
  number outside +-100000 (store colours as separate red/green/blue numbers).
- Simple mode must stay unchanged: new controls appear only in Advanced mode.
- Edit files with LF/CRLF preserved (the repo files are mostly LF in the working tree and git converts);
  never rewrite a whole file just to change a few lines.

### Testing the real app from a script (what worked, what did not)
- Start `build\paintrebuild.exe "<picture>"`, then drive it with `PostMessage(hwnd, WM_COMMAND, id, 0)`.
  `MainWindowHandle` of the started process works for the main window.
- Dialogs are modal loops: never `SendMessage` the command (it blocks); post it, wait, then find the
  dialog. **`FindWindow` by class name returned 0 in PowerShell; enumerate the process's top-level windows
  (`EnumWindows` + `GetWindowThreadProcessId` + `GetClassName`) instead.** Classes: `PaintRebuildWindow`
  (main), `PaintRebuildPhoto` (slider dialogs, scroll bars have ids 40+n, OK = 1, Cancel = 2),
  `PaintRebuildCurves`.
- Slider tests: `SendMessage(dialog, WM_HSCROLL, SB_RIGHT(7), scrollbarHwnd)` sets the maximum; read results
  back from a **saved file** (command 102 = Save, 200 = Undo) rather than from the screen: screen
  sampling and `PrintWindow` of the main window were unreliable. `PrintWindow` of a custom dialog worked.
- Call `SetProcessDPIAware()` first in the script, or mouse coordinates are scaled.
- Kill stray `paintrebuild.exe` processes before each run (`taskkill /F /IM paintrebuild.exe`).
- Do not run commands that exceed ~2 minutes in the foreground; run long scripts in the background and
  write output to a file.

### Rules of conduct (from the owner's standing instructions)
- Reply to the owner in English, short; put long runs last. Report what was verified and what was not.
- Push verified work straight to `main` (no side branches). Read lines before removing them.
- Use originals in rebuilds: icons, fonts and styles are exported from the original app, not redrawn.
- Do not give security advice about the HMS project; this project does not touch it.
- Do not delete or overwrite anything outside this repo; do not push to other repos without asking.
- When a decision is the owner's (non-goals, direction changes), ask one short question.
