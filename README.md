# ed

A lightweight GTK4 IDE with SSH remote editing, dark/light theme, git integration, and split view.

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
│ git      │  • Match highlights & scrollbar marks            │
│ status   │  • Word completion from open buffers             │
│ colors   │  • Split view (Ctrl+\)                          │
│          │  • Markdown preview (Ctrl+M, KaTeX+mermaid)     │
│          ├──────────────────────────────────────────────────┤
│ right-   │  Global Search (Ctrl+Shift+F)                   │
│ click    │  • Grep results with clickable file:line         │
│ CRUD     ├──────────────────────────────────────────────────┤
│ menu     │  Tabbed Terminals (VTE)                          │
│          │  • Local & SSH sessions                          │
├──────────┴──────────────────────────────────────────────────┤
│ Status bar: [Ln X, Col Y]              [language]            │
└─────────────────────────────────────────────────────────────┘
```

## Features

- **Tabbed editor** — GtkSourceView with syntax highlighting, line numbers, style schemes, smart auto-indent, optional current line highlight
- **Word completion** — auto-suggests words from all open buffers as you type
- **Undo/Redo** — Ctrl+Z / Ctrl+Shift+Z (GTK4 native)
- **Find & Replace** — Ctrl+F/Ctrl+H with match count, yellow highlights, scrollbar match marks, prev/next navigation
- **Global search** — Ctrl+Shift+F to grep across all project files with clickable results
- **Go to Line** — Ctrl+G jump to line number
- **Split view** — Ctrl+\ for vertical split, Ctrl+Shift+\ for horizontal; same buffer in two views
- **Tab switching** — Ctrl+Tab / Ctrl+Shift+Tab to cycle through editor tabs
- **Save As** — Ctrl+Shift+S, auto-triggered for untitled tabs
- **Unsaved changes guard** — Save/Discard/Cancel on tab close; Save All/Discard All/Cancel on window close
- **Tab context menu** — right-click tab label: Close, Close Others, Close All, Close to the Right, Close to the Left
- **Session restore** — open tabs, cursor positions, active tab, and file browser directory restored across restarts
- **File browser** — tree view with lazy loading, inotify auto-refresh, single-click navigation, targeted directory refresh
- **Git status** — file browser shows modified (orange), untracked (green), added (green), deleted (red)
- **Auto-reload** — local files monitored via GFileMonitor; SSH files polled with exponential backoff (batched stat)
- **File browser CRUD** — right-click context menu: New File, New Folder, Rename, Delete
- **Drag & drop** — drag files/folders within browser to move; drop from external file manager to copy (no-overwrite)
- **Tabbed terminals** — multiple VTE terminals with add/close
- **SSH remote editing** — browse, open, save files on remote servers; open remote directories; all CRUD and drag & drop work over SSH; batched mtime polling auto-reloads changed files; connection progress feedback; queued directory loading (max 4 concurrent)
- **Large file support** — streamed loading (64 KB chunks), mmap virtual viewer for files >50 MB with windowed scrolling
- **Settings dialog** — system font chooser, line height, line numbers, highlight current line, style scheme, dark mode toggle, debounce interval, panel visibility (show/hide file browser & terminal); **persisted** to `~/.config/ed/settings.ini`
- **Layout persistence** — window size and panel positions remembered across restarts
- **Markdown preview** — Ctrl+M opens live preview in a separate tab for `.md` files; multiple previews can be open at once; GFM tables, KaTeX math formulas (`$...$`, `$$...$$`) including multiline (`\begin{pmatrix}`), mermaid.js diagrams; zoom with Ctrl+±; WebKitGTK 6.0 loaded at runtime (optional); basic fallback when libcmark is absent
- **SSH connection bookmarks** — saved connections (without password) selectable from dropdown in SSH dialog; auto-saves new connections
- **Dark / Light theme** — One Dark-inspired dark theme, live toggle in Settings
- **Status bar** — cursor position (Ln:Col) and current language
- **Security** — no `system()` calls, argv-based SSH commands, all paths shell-quoted, secure temp files via `mkstemp`, SSH socket in `mkdtemp` directory, validated SSH port input, `g_get_tmp_dir()` for temp paths

## Dependencies

```bash
sudo apt install libgtk-4-dev libvte-2.91-gtk4-dev libgtksourceview-5-dev gcc make pkg-config

# Optional (for markdown preview):
sudo apt install libwebkitgtk-6.0-4 libcmark0.30.2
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
| Ctrl+Shift+F | Global search (grep across files) |
| Ctrl+H | Find and Replace |
| Ctrl+G | Go to Line |
| Ctrl+Z | Undo |
| Ctrl+Shift+Z | Redo |
| Ctrl+Tab | Next tab |
| Ctrl+Shift+Tab | Previous tab |
| Ctrl+1 | Toggle file browser |
| Ctrl+2 | Toggle terminal |
| Ctrl++ | Increase font size (or zoom preview) |
| Ctrl+- | Decrease font size (or zoom preview) |
| Ctrl+\ | Toggle vertical split view |
| Ctrl+Shift+\ | Toggle horizontal split view |
| Ctrl+M | Toggle markdown preview (.md files) |
| Enter | Next match (in search bar) |
| Shift+Enter | Previous match (in search bar) |
| Escape | Close search bar / global search |

## SSH

1. Menu → **SSH** → **Connect**
2. Select a saved connection or enter host, port, username, and password
3. New connections are automatically saved (without password) for reuse
4. Connection progress shown in file browser header ("Connecting...")
5. File browser shows remote files, editor reads/saves remotely, terminal connects via SSH
6. Use **File → Open Directory** to navigate to a different remote path

All operations use SSH ControlMaster — one authentication for everything.
