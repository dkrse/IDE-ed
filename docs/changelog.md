# Changelog

## 0.4.0 — 2026-03-03

### Added
- **Line height setting** — configurable vertical line spacing in editor (0.8–3.0) via `pixels_above/below_lines`
- **System font chooser** — settings dialog uses `GtkFontDialogButton` to pick from installed system fonts

### Fixed
- **SSH file browser** — remote subdirectory listing now works correctly; fixed `ssh_run_async` which was running `&&`-chained commands in local shell instead of remote shell

## 0.3.0 — 2026-03-03

### Changed
- File browser auto-refresh replaced polling (`g_timeout_add`) with **inotify** for immediate filesystem change detection (local only, skipped for SSH)
- Editor tabs switched from `GArray` (value type) to `GPtrArray` (heap-allocated `TabInfo`)
- Fixed memory leak in `update_tab_label` (`g_path_get_basename` result now freed)

### Added
- **Status bar** — shows current language and cursor position (line:column)
- **Style scheme selector** in settings dialog — choose GtkSourceView themes
- **Smart auto-indent** (`EdIndenter`) — GtkSourceIndenter that handles brace blocks and continuation lines
- **Async SSH directory expand** — subdirectories load in background with "Loading…" placeholder via `ssh_run_async`
- **Large file protection** — disables syntax highlighting for files >10 MB, refuses to open files >50 MB

## 0.2.0 — 2026-03-03

### Changed
- Split monolithic `src/ed.c` into modules: `ed.h`, `ui.c`, `editor.c`, `file_browser.c`, `terminal.c`, `ssh.c`
- Build output now in `build/` directory
- Switched from GtkTextView to **GtkSourceView 5** (line numbers, syntax-ready)
- Switched from dark theme to **light theme** (white backgrounds, dark text)
- Replaced toolbar buttons with **menubar** (File, Edit, View, SSH)
- SSH dialog now includes **password field** — automatic connection via SSH_ASKPASS (no terminal interaction)
- File browser uses **GtkListView + GtkTreeListModel** (replaced GtkTreeView)
- Terminal changed from single VTE to **tabbed terminals** (GtkNotebook with + button)

### Added
- **Menu bar**: File (New, Open File, Open Directory, Save, Close Tab), Edit (Settings), View (File Browser, Terminal), SSH (Connect, Disconnect)
- **Settings dialog** — configurable fonts/sizes for editor, file browser, terminal; line number toggle and size
- **Closable editor tabs** with subtle active indicator
- **Terminal tabs** with close buttons and "+" to add new terminals
- **Open Directory** action — changes working directory, syncs terminal via `cd`
- **Line numbers** with configurable font size (via `gutterrenderer` CSS node)
- Single-click opens files/toggles directories; arrow keys navigate only, Enter to act

### Removed
- Toolbar buttons (Files, Terminal, SSH, Disconnect) — moved to menu bar
- Dark (Zed One Dark) theme — replaced with light theme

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
- Font zoom: Ctrl+Plus to increase, Ctrl+Minus to decrease (6–72pt)
- Key bindings: Ctrl+S save, Ctrl+O open, Ctrl+W close tab, Ctrl+T new tab, Ctrl+1 toggle files, Ctrl+2 toggle terminal
- Panel headers with uppercase labels (Explorer, Terminal)
- Modified indicator (●) in tab titles
- Makefile build system (`make`, `make debug`, `make clean`)
