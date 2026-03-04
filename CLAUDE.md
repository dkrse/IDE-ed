# CLAUDE.md

## Project: ed — GTK4 IDE with SSH

### Language & Stack
- C (gnu11), GTK4, GtkSourceView 5, libvte-2.91-gtk4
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
- `src/ui.c` — CSS (light theme), menubar, key bindings, settings dialog/persistence, Go-to-Line dialog, search bar UI, status bar, activate, main
- `src/editor.c` — tabs, file I/O, GtkSourceView, search/replace, Save As, unsaved changes, file monitoring, SSH polling
- `src/file_browser.c` — EdFileItem GObject, GtkTreeListModel, local/remote populate, inotify, CRUD, drag & drop
- `src/terminal.c` — tabbed VTE terminals, spawn shell, child-exited handler
- `src/ssh.c` — SSH dialog (with password), ControlMaster (g_mkdtemp socket), SSH_ASKPASS, spawn_ssh_session, argv-based async SSH, connection feedback
- `src/indenter.c` — EdIndenter GtkSourceIndenter (smart auto-indent)
- See `docs/architecture.md` for layout, widget hierarchy, and SSH flow
- See `docs/diagrams.md` for mermaid diagrams of all major subsystems

### Conventions
- GTK4 API (not GTK3) — use `gtk_*` 4.x functions
- GTK 4.14 minimum — use `GtkFileDialog`, `gtk_css_provider_load_from_string`, `GtkListView`/`GtkTreeListModel`
- Suppress unused params with `G_GNUC_UNUSED`
- Theme: light (white backgrounds, dark text)
- SSH: ControlMaster multiplexing, password via SSH_ASKPASS (no terminal interaction)
- **No `system()` calls** — all external processes spawned via `g_spawn_async`/`g_spawn_sync` with argv arrays
- **Shell quoting** — use `g_shell_quote()` for all user-supplied paths/identifiers in remote commands
- **Secure temp files** — use `g_mkstemp()` + `fchmod()`, never predictable paths; SSH socket in `g_mkdtemp()` directory
- **Tab identity** — find `TabInfo` by `page_widget` pointer (GtkOverlay wrapping scrolled window), not array index, to survive tab reordering
- File browser: `GtkListView` + `GtkTreeListModel` + `EdFileItem` GObject, single-click/Enter to open
- Editor: `GtkSourceView` with line numbers, `gutterrenderer` CSS node for gutter font, line height via `pixels_above/below_lines`
- Settings: `GtkFontDialogButton` for system font selection (GTK 4.14+)
- File browser auto-refresh: inotify (`sys/inotify.h`) + `g_unix_fd_add` + debounce for local directories
- File browser CRUD: right-click context menu (New File, New Folder, Rename, Delete), works locally and over SSH
- Targeted dir refresh: `refresh_dir_by_path()` refreshes only affected directory, preserves tree expand state
- File monitoring (local): `GFileMonitor` per tab, auto-reloads on external change
- File monitoring (SSH): batched `stat -c %Y` polling every 2s for all open tabs in one SSH call
- SSH command optimization: `ssh_build_argv()` builds argv directly, no string→parse round-trip
- Drag & drop: internal move (GtkDragSource/GtkDropTarget per row in factory bind/unbind), external copy (GdkFileList)
- Search: shared `GtkSourceSearchSettings`, lazy per-tab `GtkSourceSearchContext`, `GtkRevealer` overlay
- Scrollbar match marks: `GtkDrawingArea` overlay per tab with cairo yellow ticks, cached match line positions
- Settings persistence: `~/.config/ed/settings.ini` via GKeyFile, loaded at startup, saved on Settings Apply
- Undo/Redo: GTK4 native `gtk_text_buffer_undo/redo`, Ctrl+Z / Ctrl+Shift+Z
- External drop: no-overwrite policy (local `G_FILE_COPY_NONE`, SSH `test -e` check)
- Unsaved changes: `GtkAlertDialog` on tab close (Save/Discard/Cancel) and window close (Save All/Discard All/Cancel)
- Save As: `GtkFileDialog` save dialog, auto-triggered for untitled tabs on Ctrl+S
- Smart indent: `EdIndenter` implements `GtkSourceIndenter` interface

### Key Files
- `src/ed.h` — shared header
- `src/ui.c` — main entry point, CSS, menubar, key bindings, settings
- `Makefile` — build system
- `docs/architecture.md` — layout, widget hierarchy, SSH flow, structure
- `docs/diagrams.md` — mermaid diagrams (overview, data flow, tab lifecycle, search, SSH, DnD)
- `docs/changelog.md` — version history
