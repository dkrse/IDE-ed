# ed

A lightweight GTK4 IDE with SSH remote editing.

```
┌─────────────────────────────────────────────────┐
│ Menu: [File] [Edit] [View] [SSH]                │
├──────────┬──────────────────────────────────────┤
│ File     │  Tabbed Editor (GtkSourceView)       │
│ Browser  │                                      │
│          ├──────────────────────────────────────┤
│          │  Tabbed Terminals                     │
└──────────┴──────────────────────────────────────┘
```

## Features

- **File browser** — GtkTreeListModel, single-click navigation, lazy directory loading, inotify auto-refresh
- **Tabbed editor** — GtkSourceView with line numbers, syntax highlighting, style scheme selection, smart auto-indent
- **Tabbed terminals** — multiple VTE terminals with add/close
- **SSH remote editing** — browse, open, and save files on remote servers (async directory loading)
- **Settings dialog** — system font chooser, line height, line numbers, style scheme
- **Status bar** — current language and cursor position
- **Light theme** — clean white/gray UI

## Dependencies

```bash
sudo apt install libgtk-4-dev libvte-2.91-gtk4-dev libgtksourceview-5-dev gcc make pkg-config
```

## Build & Run

```bash
make
./build/ed
```

## Keyboard Shortcuts

| Key | Action |
|-----|--------|
| Ctrl+S | Save current file |
| Ctrl+O | Open file dialog |
| Ctrl+W | Close current tab |
| Ctrl+T | New empty tab |
| Ctrl+1 | Toggle file browser |
| Ctrl+2 | Toggle terminal |
| Ctrl++ | Increase font size |
| Ctrl+- | Decrease font size |

## SSH

1. Menu → **SSH** → **Connect**
2. Enter host, port, username, and password
3. Connection is established automatically in the background
4. File browser shows remote files, editor reads/saves remotely, terminal connects via SSH

All operations use SSH ControlMaster — one authentication for everything.
