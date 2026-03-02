# ed

A lightweight GTK4 IDE with SSH remote editing.

```
┌─────────────────────────────────────────────┐
│ Toolbar: [Files] [Terminal]    [SSH] [Disc.] │
├──────────┬──────────────────────────────────┤
│ File     │  Tabbed Editor                   │
│ Browser  │                                  │
│          ├──────────────────────────────────┤
│          │  Terminal                         │
└──────────┴──────────────────────────────────┘
```

## Features

- **File browser** — single-click navigation, lazy directory loading
- **Tabbed editor** — multiple files, modified indicator, monospace
- **VTE terminal** — local shell or SSH session
- **SSH remote editing** — browse, open, and save files on remote servers
- **Zed-inspired dark theme**

## Dependencies

```bash
sudo apt install libgtk-4-dev libvte-2.91-gtk4-dev gcc make pkg-config
```

## Build & Run

```bash
make
./ed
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

1. Click **SSH** in the toolbar
2. Enter host, port, and username
3. Authenticate in the terminal (password or key)
4. File browser shows remote files, editor reads/saves remotely

All operations use SSH ControlMaster — one authentication for everything.
