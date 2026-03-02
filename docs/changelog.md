# Changelog

## 0.1.0 — 2026-03-02

### Added
- GTK4 application with three-panel layout (file browser, editor, terminal)
- Tabbed text editor with GtkTextView (monospace, multiple tabs)
- VTE terminal with local shell
- File browser with GtkTreeView, lazy directory loading, sorted (dirs first)
- SSH remote connectivity via ControlMaster multiplexing
  - Interactive authentication in VTE terminal (password/key)
  - Remote file browsing via `ssh ls`
  - Remote file reading via `ssh cat`
  - Remote file saving via `ssh cat >`
  - Auto-detection of master socket readiness
- SSH connect/disconnect dialog
- Single-click and Enter key to open files/toggle directories
- Folder icons (closed/open), no icon for files
- Zed One Dark inspired theme (CSS)
  - Dark backgrounds (#282c33, #2f343e, #3b414d)
  - Blue accent on active tab (#74ade8)
  - One Dark ANSI terminal palette
  - Minimal scrollbars, subtle borders
- Font zoom: Ctrl+Plus to increase, Ctrl+Minus to decrease (6–72pt)
- Key bindings: Ctrl+S save, Ctrl+O open, Ctrl+W close tab, Ctrl+T new tab, Ctrl+1 toggle files, Ctrl+2 toggle terminal
- Panel headers with uppercase labels (Explorer, Terminal)
- Modified indicator (●) in tab titles
- Makefile build system (`make`, `make debug`, `make clean`)
