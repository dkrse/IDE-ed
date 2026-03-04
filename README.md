# ed

A lightweight GTK4 IDE with SSH remote editing.

```
┌─────────────────────────────────────────────────────────────┐
│ Menu: [File] [Edit] [View] [SSH]                            │
├──────────┬──────────────────────────────────────────────────┤
│ File     │  ┌ Search Bar (Ctrl+F / Ctrl+H) ──────────────┐ │
│ Browser  │  │  Find entry | N of M | Prev | Next | Close │ │
│          │  │  Replace entry | Replace | Replace All      │ │
│ Tree     │  └────────────────────────────────────────────┘ │
│ view     │  Tabbed Editor (GtkSourceView)                  │
│          │  • Syntax highlighting & line numbers            │
│ right-   │  • Match highlights & scrollbar marks            │
│ click    ├──────────────────────────────────────────────────┤
│ CRUD     │  Tabbed Terminals (VTE)                          │
│ menu     │  • Local & SSH sessions                          │
├──────────┴──────────────────────────────────────────────────┤
│ Status bar: [language] [line:col]                            │
└─────────────────────────────────────────────────────────────┘
```

## Features

- **Tabbed editor** — GtkSourceView with syntax highlighting, line numbers, style schemes, smart auto-indent
- **Undo/Redo** — Ctrl+Z / Ctrl+Shift+Z (GTK4 native)
- **Find & Replace** — Ctrl+F/Ctrl+H with match count, yellow highlights, scrollbar match marks, prev/next navigation
- **Go to Line** — Ctrl+G jump to line number
- **Tab switching** — Ctrl+Tab / Ctrl+Shift+Tab to cycle through editor tabs
- **Save As** — Ctrl+Shift+S, auto-triggered for untitled tabs
- **Unsaved changes guard** — Save/Discard/Cancel on tab close; Save All/Discard All/Cancel on window close
- **File browser** — tree view with lazy loading, inotify auto-refresh, single-click navigation, targeted directory refresh
- **Auto-reload** — local files monitored via GFileMonitor; SSH files polled every 2s (batched stat for all tabs)
- **File browser CRUD** — right-click context menu: New File, New Folder, Rename, Delete
- **Drag & drop** — drag files/folders within browser to move; drop from external file manager to copy (no-overwrite)
- **Tabbed terminals** — multiple VTE terminals with add/close
- **SSH remote editing** — browse, open, save files on remote servers; all CRUD and drag & drop work over SSH; batched mtime polling auto-reloads changed files; connection progress feedback
- **Settings dialog** — system font chooser, line height, line numbers, style scheme; **persisted** to `~/.config/ed/settings.ini`
- **Status bar** — cursor position (Ln:Col) and current language
- **Light theme** — clean white/gray UI
- **Security** — no `system()` calls, argv-based SSH commands, all paths shell-quoted, secure temp files via `mkstemp`, SSH socket in `mkdtemp` directory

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
| Ctrl+Shift+S | Save As |
| Ctrl+O | Open file dialog |
| Ctrl+W | Close current tab (with unsaved prompt) |
| Ctrl+T | New empty tab |
| Ctrl+F | Find |
| Ctrl+H | Find and Replace |
| Ctrl+G | Go to Line |
| Ctrl+Z | Undo |
| Ctrl+Shift+Z | Redo |
| Ctrl+Tab | Next tab |
| Ctrl+Shift+Tab | Previous tab |
| Ctrl+1 | Toggle file browser |
| Ctrl+2 | Toggle terminal |
| Ctrl++ | Increase font size |
| Ctrl+- | Decrease font size |
| Enter | Next match (in search bar) |
| Shift+Enter | Previous match (in search bar) |
| Escape | Close search bar |

## SSH

1. Menu → **SSH** → **Connect**
2. Enter host, port, username, and password
3. Connection progress shown in file browser header ("Connecting...")
4. File browser shows remote files, editor reads/saves remotely, terminal connects via SSH

All operations use SSH ControlMaster — one authentication for everything.
