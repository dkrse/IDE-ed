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
- `src/ui.c` — CSS (light theme), menubar, key bindings, settings dialog, activate, main
- `src/editor.c` — tabs, file I/O, GtkSourceView, font/line-number/line-height settings
- `src/file_browser.c` — EdFileItem GObject, GtkTreeListModel, local/remote populate, inotify auto-refresh
- `src/terminal.c` — tabbed VTE terminals, spawn shell, child-exited handler
- `src/ssh.c` — SSH dialog (with password), ControlMaster, SSH_ASKPASS, spawn_ssh_session, async SSH
- `src/indenter.c` — EdIndenter GtkSourceIndenter (smart auto-indent)
- See `docs/architecture.md` for layout and SSH flow

### Conventions
- GTK4 API (not GTK3) — use `gtk_*` 4.x functions
- GTK 4.14 minimum — use `GtkFileDialog`, `gtk_css_provider_load_from_string`, `GtkListView`/`GtkTreeListModel`
- Suppress unused params with `G_GNUC_UNUSED`
- Theme: light (white backgrounds, dark text)
- SSH: ControlMaster multiplexing, password via SSH_ASKPASS (no terminal interaction)
- File browser: `GtkListView` + `GtkTreeListModel` + `EdFileItem` GObject, single-click/Enter to open
- Editor: `GtkSourceView` with line numbers, `gutterrenderer` CSS node for gutter font, line height via `pixels_above/below_lines`
- Settings: `GtkFontDialogButton` for system font selection (GTK 4.14+)
- File browser auto-refresh: inotify (`sys/inotify.h`) + `g_unix_fd_add` + debounce, skipped for SSH
- Smart indent: `EdIndenter` implements `GtkSourceIndenter` interface

### Key Files
- `src/ed.h` — shared header
- `src/ui.c` — main entry point, CSS, menubar, key bindings, settings
- `Makefile` — build system
- `docs/architecture.md` — layout, SSH flow, structure
- `docs/changelog.md` — version history
