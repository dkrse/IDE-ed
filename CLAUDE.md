# CLAUDE.md

## Project: ed — GTK4 IDE with SSH

### Language & Stack
- C (gnu11), GTK4, libvte-2.91-gtk4
- Build: `make` (Makefile, not meson)
- Single source file: `src/ed.c`

### Build
```bash
make          # release build (-O2)
make debug    # debug build (-O0 -g)
make clean    # remove binary
```

### Architecture
- All code in `src/ed.c` (~1350 lines)
- `EdApp` struct holds all application state
- See `docs/architecture.md` for layout and SSH flow

### Conventions
- GTK4 API (not GTK3) — use `gtk_*` 4.x functions
- GTK 4.8 compatibility (Debian bookworm) — no GtkFileDialog, use GtkFileChooserNative
- `gtk_css_provider_load_from_data(css, data, -1)` — not `load_from_string`
- Suppress unused params with `G_GNUC_UNUSED`
- Theme: Zed One Dark color palette
- SSH: ControlMaster multiplexing, interactive auth in VTE terminal
- File browser: single-click/Enter to open, no expander arrows, folder icons only

### Key Files
- `src/ed.c` — entire application
- `Makefile` — build system
- `docs/architecture.md` — layout, SSH flow, structure
- `docs/changelog.md` — version history
