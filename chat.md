# paint_rebuild �?" append-only session log

Newest entries are appended at the bottom. One coherent change = one article + one commit + one push. Rules: `general_rules_read_first_v7.md`.

## 2026-12-09 �?" Final: Regenerate portable to E:\projects\1output\paint_rebuild\ and E:\projects\1output\paint_rebuild.zip via tools\build_portable.ps1

Successfully ran `tools\build_portable.ps1`. Output:
- portable: E:\projects\Pic editors\1output\paint_rebuild
- zip: E:\projects\1output\paint_rebuild.zip (1037086 bytes, 617 icons)

Git state: main at latest commit, synced with origin/main; working tree clean.

- Added 12.5% zoom level (command ID 328) to View tab, with menu text "Zoom 12.5%" and selftest support. Zoom module already supported 12.5%-1600% range via `pr::ZoomStop` / `pr::ZoomedOut`.
- Added Ctrl+R keyboard shortcut to toggle rulers (`g_rulerVisible`) in the main WndProc `WM_KEYDOWN` handler.
- Self-test: 720 checks, 0 FAIL (unchanged baseline).
- Git: `main` at latest commit, synced with `origin/main`; working tree clean after commit.
