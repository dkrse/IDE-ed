# CLAUDE.md

## Project: ed — GTK4 IDE with SSH

### Language & Stack
- C (gnu11), GTK4, GtkSourceView 5, libvte-2.91-gtk4, libdl (dlopen)
- Build: `make` (Makefile, not meson)
- Source files in `src/` with shared header `src/ed.h`

### Build
```bash
make          # release build (-O2), output in build/
make debug    # debug build (-O0 -g)
make clean    # remove build directory
```

### Architecture
- `EdApp` struct holds all application state (defined in `src/ed.h`)
- `src/ed.h` — shared header (types, forward declarations)
- `src/ui.c` — CSS (light+dark themes), menubar, key bindings, settings dialog/persistence, session save/restore, Go-to-Line dialog, search bar UI, status bar, activate, main
- `src/editor.c` — tabs, file I/O (streamed + mmap), GtkSourceView, search/replace, Save As, unsaved changes, file monitoring, SSH polling, global search, split view, word completion
- `src/file_browser.c` — EdFileItem GObject, GtkTreeListModel, local/remote populate (async), inotify, CRUD, drag & drop, git status integration
- `src/terminal.c` — tabbed VTE terminals, spawn shell, child-exited handler
- `src/ssh.c` — SSH dialog (with password + bookmarks), ControlMaster (g_mkdtemp socket), SSH_ASKPASS, spawn_ssh_session, argv-based async SSH, connection feedback, exponential backoff polling
- `src/indenter.c` — EdIndenter GtkSourceIndenter (smart auto-indent)
- `src/markdown.c` — markdown preview via dlopen (WebKitGTK 6.0 + libcmark optional), KaTeX math, mermaid diagrams, basic fallback converter, debounced live preview
- See `docs/architecture.md` for layout, widget hierarchy, and SSH flow
- See `docs/diagrams.md` for mermaid diagrams of all major subsystems

### Conventions
- GTK4 API (not GTK3) — use `gtk_*` 4.x functions
- GTK 4.14 minimum — use `GtkFileChooserDialog` (fast, no portal), `gtk_css_provider_load_from_string`, `GtkListView`/`GtkTreeListModel`
- Suppress unused params with `G_GNUC_UNUSED`
- Theme: light/dark with CSS variants, toggled in Settings
- SSH: ControlMaster multiplexing, password via SSH_ASKPASS (no terminal interaction)
- **No `system()` calls** — all external processes spawned via `g_spawn_async`/`g_spawn_sync` with argv arrays
- **Shell quoting** — use `g_shell_quote()` for all user-supplied paths/identifiers in remote commands
- **Secure temp files** — use `g_mkstemp()` + `fchmod()`, never predictable paths; SSH socket in `g_mkdtemp()` directory
- **Tab identity** — find `TabInfo` by `page_widget` pointer (GtkOverlay wrapping scrolled window), not array index, to survive tab reordering
- **Hash map tab lookup** — `GHashTable` for O(1) widget→TabInfo lookups via `find_tab_by_widget()`
- File browser: `GtkListView` + `GtkTreeListModel` + `EdFileItem` GObject, single-click/Enter to open
- Editor: `GtkSourceView` with line numbers, `gutterrenderer` CSS node for gutter font, line height via `pixels_above/below_lines`
- Settings: `GtkFontDialogButton` for system font selection (GTK 4.14+)
- File browser auto-refresh: inotify (`sys/inotify.h`) + `g_unix_fd_add` + configurable debounce for local directories
- File browser CRUD: right-click context menu (New File, New Folder, Rename, Delete), works locally and over SSH
- Targeted dir refresh: `refresh_dir_by_path()` refreshes only affected directory, preserves tree expand state
- File monitoring (local): `GFileMonitor` per tab, auto-reloads on external change
- File monitoring (SSH): batched `stat -c %Y` polling with exponential backoff (100ms→2s) for all open tabs in one SSH call
- SSH command optimization: `ssh_build_argv()` builds argv directly, no string→parse round-trip
- SSH file size check: async `stat -c %s` before remote reads, rejects >50 MB
- Drag & drop: internal move (GtkDragSource/GtkDropTarget per row in factory bind/unbind), external copy (GdkFileList)
- Search: shared `GtkSourceSearchSettings`, lazy per-tab `GtkSourceSearchContext`, `GtkRevealer` overlay
- Global search: grep across files in background GTask thread, results in GtkListBox panel
- Scrollbar match marks: `GtkDrawingArea` overlay per tab with cairo yellow ticks, cached match line positions
- Session restore: `~/.config/ed/session.ini` saves/restores open tabs, cursor positions, active tab, file browser directory
- Settings persistence: `~/.config/ed/settings.ini` via GKeyFile, loaded at startup, saved on Settings Apply
- Undo/Redo: GTK4 native `gtk_text_buffer_undo/redo`, Ctrl+Z / Ctrl+Shift+Z
- External drop: no-overwrite policy (local `G_FILE_COPY_NONE`, SSH `test -e` check)
- Unsaved changes: `GtkAlertDialog` on tab close (Save/Discard/Cancel) and window close (Save All/Discard All/Cancel)
- Save As: `GtkFileChooserDialog` save dialog, auto-triggered for untitled tabs on Ctrl+S
- Smart indent: `EdIndenter` implements `GtkSourceIndenter` interface
- Word completion: `GtkSourceCompletionWords` shared provider across all tabs
- Git status: async `git status --porcelain`, colored labels in file browser
- Split view: GtkPaned with second GtkSourceView on same buffer, Ctrl+\ / Ctrl+Shift+\
- Dark theme: CSS_DARK / CSS_LIGHT macros, `load_css(dark)`, persisted dark_mode in settings
- Markdown preview: `dlopen`/`dlsym` for WebKitGTK 6.0 and libcmark (optional runtime deps), Ctrl+M opens in separate tab (MdPreviewTab), multiple previews allowed, GFM table conversion (`convert_tables()` before cmark), math protection (placeholders before conversion, katex.render() on spans), zoom via Ctrl+±, 500ms debounce, KaTeX + mermaid.js CDN, HW accel disabled
- Tab context menu: right-click on tab label → Close, Close Others, Close All, Close to Right/Left; uses GtkPopover with buttons + g_idle_add for safe deferred close
- Tab insertion: new tabs inserted after current tab (`gtk_notebook_insert_page`), `add_new_tab` returns GPtrArray index (not notebook page index)
- SSH bookmarks: connections saved to `~/.config/ed/connections.ini` via GKeyFile, dropdown in SSH dialog, auto-fill, delete
- SSH remote dir open: custom dialog with path entry, `test -d` verification, clears old entries before populate
- SSH dir load queue: max 4 concurrent SSH directory listings (`MAX_SSH_DIR_CONCURRENT`), prevents channel exhaustion
- SSH ControlPersist: `ControlPersist=yes` in master argv for reliability
- Fast file dialogs: `GtkFileChooserDialog` (deprecated but instant) replaces portal-based `GtkFileDialog`
- Panel visibility: show/hide file browser and terminal in Settings, persisted in `[view]` section of `settings.ini`
- Layout persistence: window size and paned positions saved to `[layout]` in `session.ini`, restored on startup
- Highlight current line: native `gtk_source_view_set_highlight_current_line()`, toggle in Settings, persisted
- SSH port validation: `g_ascii_strtoll()` + range 1–65535 (no `atoi`)
- Secure temp paths: `g_get_tmp_dir()` for askpass and SSH socket (no hardcoded `/tmp`)
- Mmap error handling: `MAP_FAILED` → error tab with `errno` message
- Async mmap line index: GTask worker thread, "Building line index…" feedback
- Streamed file loading: 64 KB chunks for local and SSH files
- Mmap virtual viewer: files >50 MB via mmap + windowed 500-line viewport
- Incremental highlighting: deferred for files >10 MB

### Key Files
- `src/ed.h` — shared header
- `src/ui.c` — main entry point, CSS, menubar, key bindings, settings
- `Makefile` — build system
- `docs/architecture.md` — layout, widget hierarchy, SSH flow, structure
- `docs/diagrams.md` — mermaid diagrams (overview, data flow, tab lifecycle, search, SSH, DnD, session, split, git, theme, markdown, bookmarks)
- `docs/changelog.md` — version history
