# Changelog

## 1.4.0 — 2026-03-20

### Added
- **Markdown preview in separate tab** — Ctrl+M now opens preview in a new notebook tab ("Preview: filename") instead of a split pane; multiple preview tabs can be open simultaneously; closing the editor tab auto-closes its preview
- **Markdown preview zoom** — Ctrl+Plus/Minus zooms the WebKitWebView (zoom-level 0.25–5.0) when a preview tab is active
- **Multiline LaTeX math** — math expressions (`$...$`, `$$...$$`) are now protected before markdown conversion using placeholder tokens; supports multiline constructs like `\begin{pmatrix}`; rendered via explicit `katex.render()` on `<span class="katex-display/katex-inline">` elements instead of auto-render
- **Tab context menu** — right-click on any editor tab label shows: Close, Close Others, Close All, Close to the Right, Close to the Left
- **Tab insertion order** — new tabs open next to the current tab (not appended at the end)
- **File browser session restore** — last opened directory (cwd) saved to `session.ini` and restored on startup
- **GFM table support** — markdown tables (`| ... |` with separator line) converted to HTML `<table>` before cmark/fallback processing; cmark only supports CommonMark (no tables)
- **Dependencies documentation** — `docs/dependencies.md` with build, runtime, system, and CDN dependencies (Debian Trixie versions)

### Changed
- **Markdown preview full width** — removed `max-width: 800px` constraint, preview now fills the entire tab width
- **MdPreviewTab struct** — preview state moved from TabInfo fields (md_webview, md_paned, md_debounce_id) to dedicated MdPreviewTab struct with GPtrArray on EdApp

### Fixed
- **Tab index regression** — `add_new_tab` correctly returns GPtrArray index after switch from `append_page` to `insert_page`
- **File browser double populate** — initial populate deferred to single `refresh_file_browser()` call in activate, preventing async race with session restore

## 1.3.0 — 2026-03-05

### Added
- **Highlight current line** — Settings checkbox to enable/disable current line highlighting; uses native `gtk_source_view_set_highlight_current_line()` with style scheme colors; applied per-tab at creation time; persisted in `settings.ini`

### Security
- **SSH port validation** — replaced `atoi()` with `g_ascii_strtoll()` + range check (1–65535) for SSH port input
- **Secure temp directory** — `/tmp` paths replaced with `g_get_tmp_dir()` for askpass script and SSH socket directory (respects `$TMPDIR`, works with noexec `/tmp`)
- **Mmap error handling** — `MAP_FAILED` now shows user-visible error in tab instead of silent return; includes `errno` message

### Changed
- **Async mmap line index** — `mmap_build_line_index()` moved to GTask worker thread; UI shows "Building line index…" during indexing instead of freezing

## 1.2.0 — 2026-03-05

### Added
- **Fast file dialogs** — replaced portal-based `GtkFileDialog` with `GtkFileChooserDialog` for instant Open File, Open Directory, and Save As dialogs (avoids xdg-desktop-portal D-Bus latency)
- **SSH remote directory opening** — custom dialog to open a directory on the remote SSH server by entering a path; verifies with `ssh test -d` before switching
- **SSH directory load queue** — max 4 concurrent SSH directory listings (`MAX_SSH_DIR_CONCURRENT`); prevents "channel open failed" errors when expanding many directories at once
- **Markdown preview tab icon** — `.md` files show an eye icon button (view-reveal-symbolic) in the tab label to toggle preview
- **Panel visibility settings** — Settings dialog checkboxes to show/hide file browser and terminal; persisted in `[view]` section of `settings.ini`
- **Layout persistence** — window size and paned positions (outer, inner) saved to `[layout]` section of `session.ini`; restored on next startup

### Changed
- **SSH ControlPersist** — added `ControlPersist=yes` to SSH master argv for connection reliability
- **SSH directory clear** — `g_list_store_remove_all()` called before `populate_file_store_remote()` to prevent stale entries when switching remote directories

## 1.1.0 — 2026-03-05

### Added
- **Markdown preview (Ctrl+M)** — live preview for `.md` files with split pane (editor | preview); uses WebKitGTK 6.0 loaded via `dlopen` (optional runtime dependency); libcmark for conversion with basic regex fallback; KaTeX CDN for LaTeX math formulas (`$...$`, `$$...$$`); mermaid.js CDN for diagram rendering; 500ms debounced live updates; dark/light theme variants; hardware acceleration disabled for GPU compatibility
- **SSH connection bookmarks** — connections saved (without password) to `~/.config/ed/connections.ini`; dropdown selector in SSH dialog with "New connection..." option; auto-fills host/port/user from saved bookmark; delete button to remove bookmarks

### Changed
- **Makefile** — added `src/markdown.c` to SRC, `-ldl` to LDFLAGS for dlopen support

## 1.0.0 — 2026-03-05

### Added
- **Session restore** — open tabs, cursor positions, and active tab saved to `~/.config/ed/session.ini` on window close; restored on next startup; skips missing local files and mmap tabs
- **Git integration** — file browser shows git status colors: orange (modified), green (untracked/added), red (deleted); async `git status --porcelain` on startup and inotify refresh
- **Global search (Ctrl+Shift+F)** — grep across all project files; results panel at bottom of editor with clickable file:line entries; capped at 500 results; Escape to close
- **Word completion** — `GtkSourceCompletionWords` provider shared across all tabs; suggests words (min 3 chars) from all open buffers as you type
- **Dark theme** — One Dark-inspired dark CSS variant; toggle via Settings → "Dark mode" checkbox; persisted in settings.ini; live-switches without restart
- **Split view** — Ctrl+\ toggles vertical split (side-by-side), Ctrl+Shift+\ toggles horizontal split (top/bottom); both views share the same buffer; toggle again to close
- **Streamed file loading** — local and SSH files loaded in 64 KB chunks with progress display; prevents UI freeze on large files
- **Mmap virtual viewer** — files >50 MB opened read-only via mmap with windowed line loading (500-line viewport); virtual scrolling through gigabyte files
- **Hash map tab lookup** — `GHashTable` for O(1) widget→TabInfo lookups (was O(n) linear scan)
- **Configurable inotify debounce** — "File refresh delay (ms)" setting in Settings dialog (100–2000 ms)
- **SSH file size check** — async `stat -c %s` before remote file reads; rejects >50 MB, warns >10 MB
- **Async local directory scan** — `populate_file_store()` runs in background thread via GTask
- **SSH exponential backoff** — connection polling uses exponential backoff (100ms→2000ms cap) instead of fixed interval
- **Incremental syntax highlighting** — large files (>10 MB) disable highlighting before text insert, enable after for lazy processing

## 0.9.0 — 2026-03-04

### Added
- **Undo/Redo (Ctrl+Z / Ctrl+Shift+Z)** — uses GTK4 native `gtk_text_buffer_undo/redo`; also available in Edit menu
- **Go-to-Line (Ctrl+G)** — modal dialog to jump to a specific line number; also in Edit menu
- **Ctrl+Tab / Ctrl+Shift+Tab** — cycle forward/backward through editor tabs with wraparound
- **Settings persistence** — all settings saved to `~/.config/ed/settings.ini` via GKeyFile; loaded at startup
- **Cursor position in status bar** — shows "Ln X, Col Y", updated on every cursor move via `notify::cursor-position`
- **SSH connection feedback** — file browser header shows animated "Connecting." / "Connecting.." / "Connecting..." during connection; shows "Connection failed" on timeout

### Fixed
- **SSH socket path security** — replaced predictable `/tmp/ed-ssh-PID` with `g_mkdtemp()` random directory + `/ctl` socket inside; directory cleaned up on disconnect
- **Debug log spam** — `g_message("inotify: ...")` changed to `g_debug()` (hidden in production unless `G_MESSAGES_DEBUG` is set)
- **draw_match_marks O(n) per frame** — match line positions now cached in `int[]` array, rebuilt only when `occurrences-count` changes; draw function iterates cached array instead of searching all matches
- **populate_file_store_remote blocking UI** — root SSH directory listing now uses `ssh_run_async()` with callback instead of synchronous `ssh_run()`; extracted shared `parse_remote_ls_into_store()` helper
- **External drop overwrites files without confirmation** — local copies now use `G_FILE_COPY_NONE` (skip existing files); SSH uploads check `test -e` before uploading and skip if file exists
- **DnD drag source ref leak** — drag item ref now held via `g_object_set_data_full()` on drag controller (was leaking via `g_signal_connect` user_data)
- **ssh_build_cmd double quoting** — removed `g_shell_quote()` from ControlPath and user@host in legacy string builder
- **modified=FALSE before async SSH save** — now set only in async callback on success; local saves remain synchronous

## 0.7.0 — 2026-03-04

### Added
- **Auto-reload on external change (local)** — `GFileMonitor` per tab detects filesystem changes and reloads file content automatically (skipped if tab has unsaved changes)
- **Auto-reload on external change (SSH)** — batched `stat -c %Y` polling every 2 seconds checks mtime of all open SSH tabs in a single SSH call; reloads content when mtime changes
- **Targeted directory refresh** — CRUD and drag & drop operations now refresh only the affected directory's children, preserving tree expand state of other directories

### Changed
- **SSH argv optimization** — `ssh_run` and `ssh_run_async` now build argv arrays directly via `ssh_build_argv()` instead of building a command string and re-parsing it with `g_shell_parse_argv()`; eliminates unnecessary string allocation and parsing overhead
- **Async mtime fetch** — remote file mtime after load is now fetched asynchronously (was blocking UI with synchronous `ssh_run()`)
- **Removed redundant tab-switch reload** — SSH file reload on `switch-page` removed; polling handles change detection automatically
- **Double stat() eliminated** — `open_file_in_tab()` now calls `stat()` once for both size guard and large-file check
- **Removed unused `tab_index`** from `AsyncLoadCtx` struct

## 0.6.0 — 2026-03-04

### Added
- **Find & Replace (Ctrl+H)** — replace entry row below search bar with Replace and Replace All buttons; uses `GtkSourceSearchContext` replace methods
- **Save As (Ctrl+Shift+S)** — `GtkFileDialog` save dialog; Ctrl+S on untitled tabs now triggers Save As automatically; sets language from new filename
- **Unsaved changes warning** — tab close (X button, Ctrl+W) shows Save/Discard/Cancel dialog if modified; window close checks all tabs with Save All/Discard All/Cancel
- **File browser CRUD** — right-click context menu with New File, New Folder, Rename, Delete; name input dialogs; works both locally and over SSH
- **File browser drag & drop** — drop files from external file manager to copy into project; drag files/folders within browser to move between directories
- **Find and Replace menu item** — Edit → Find and Replace

### Changed
- `close_current_tab()` now routes through `close_tab_with_confirm()` for unsaved changes check
- `save_current_tab()` redirects to `save_as_current_tab()` when filepath is NULL (was silently failing)
- Tab identity now uses `page_widget` (GtkOverlay) instead of `scrolled` directly
- Rename in file browser updates open tab paths; delete closes affected tabs

## 0.5.0 — 2026-03-04

### Added
- **Ctrl+F Search bar** — GtkRevealer overlay at top-right of editor with search entry, match count ("N of M"), prev/next navigation (Enter/Shift+Enter), close (Escape)
- **Search highlighting** — GtkSourceSearchContext highlights all matches yellow in the editor
- **Scrollbar match marks** — GtkDrawingArea overlay on right edge of each tab shows yellow tick marks at match positions
- **Find menu item** — Edit → Find

### Security
- **Command injection prevention** — replaced all `system()` calls in SSH with `g_spawn_sync`/`g_spawn_async` using argv arrays; all shell arguments (paths, user@host) now escaped via `g_shell_quote()`
- **Askpass hardening** — temp askpass script created via `g_mkstemp()` with `fchmod()` before writing (no TOCTOU race, unpredictable filename)
- **Terminal cd injection** — directory path in `cd` command sent to VTE now properly quoted

### Fixed
- **Use-after-free on remote save** — text buffer passed to `g_subprocess_communicate_utf8_async` is now freed in the async callback instead of immediately after the call
- **Tab reorder crash** — tab close and current-tab lookup now find `TabInfo` by widget pointer instead of array index, preventing desync after drag-reordering tabs
- **Indenter tab calculation** — tab-mode indent now correctly divides column width by `tab_width` (e.g. 8 columns = 2 tabs at width 4, not 8 tabs)
- **SSH polling timeout** — connection polling now stops after 30 seconds with a warning instead of running indefinitely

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
