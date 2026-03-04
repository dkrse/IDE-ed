# Architecture

## Overview

ed is a modular GTK4 IDE written in C, split across 7 source files with a shared header. It features three panels: file browser, tabbed text editor (GtkSourceView), and tabbed VTE terminal. It supports SSH remote editing with password-based authentication.

## Layout

```
┌─────────────────────────────────────────────────────────────┐
│ Menu: [File] [Edit] [View] [SSH]                            │
├──────────┬──────────────────────────────────────────────────┤
│ File     │  ┌─ GtkOverlay (editor_overlay) ───────────────┐ │
│ Browser  │  │  GtkRevealer (search bar + replace bar)     │ │
│          │  │  GtkNotebook (tabbed editor)                 │ │
│ GtkList  │  │    GtkOverlay (page_widget per tab)         │ │
│ View     │  │      GtkScrolledWindow → GtkSourceView      │ │
│          │  │      GtkDrawingArea (match marks overlay)    │ │
│ right-   │  └─────────────────────────────────────────────┘ │
│ click    ├──────────────────────────────────────────────────┤
│ context  │  GtkNotebook (tabbed terminals)                  │
│ menu     │    VteTerminal per tab                           │
├──────────┴──────────────────────────────────────────────────┤
│ Status bar: [Ln X, Col Y]              [language]            │
└─────────────────────────────────────────────────────────────┘
```

- **Outer GtkPaned** (horizontal) — file browser | right panel
- **Inner GtkPaned** (vertical) — editor overlay | terminal notebook

## Widget Hierarchy

```mermaid
graph TD
    Window --> VBox
    VBox --> OuterPaned
    VBox --> StatusBar

    OuterPaned --> FilePanel["File Panel<br/>(file_panel)"]
    OuterPaned --> InnerPaned

    FilePanel --> PanelHeader["Header + Refresh btn"]
    FilePanel --> FileScrolled["GtkScrolledWindow"]
    FileScrolled --> FileTree["GtkListView<br/>(file_tree)"]
    FileTree --> ContextMenu["GtkPopover<br/>(context menu)"]

    InnerPaned --> EditorOverlay["GtkOverlay<br/>(editor_overlay)"]
    InnerPaned --> TermBox["Terminal Panel"]

    EditorOverlay --> Notebook["GtkNotebook<br/>(notebook)"]
    EditorOverlay --> RevealerWrap["Search Revealer"]
    RevealerWrap --> SearchBar["Find entry + count + nav"]
    RevealerWrap --> ReplaceBar["Replace entry + buttons"]

    Notebook --> PageWidget["GtkOverlay<br/>(page_widget)"]
    PageWidget --> Scrolled["GtkScrolledWindow"]
    PageWidget --> MatchOverlay["GtkDrawingArea<br/>(match marks)"]
    Scrolled --> SourceView["GtkSourceView"]

    TermBox --> TermNotebook["GtkNotebook<br/>(term_notebook)"]
    TermNotebook --> VTE["VteTerminal"]
```

## Source Structure

```
src/
├── ed.h             Shared header (EdApp, TabInfo, EdFileItem, EdIndenter, forward declarations)
├── ui.c             CSS, menubar, key bindings, settings dialog/persistence, Go-to-Line, search bar UI, status bar, activate, main
├── editor.c         Tab management, file I/O, GtkSourceView, search/replace, Save As, unsaved changes, file monitoring, SSH polling
├── file_browser.c   EdFileItem GObject, GtkTreeListModel, populate local/remote, inotify, CRUD, drag & drop
├── terminal.c       Tabbed VTE terminals, spawn shell, child-exited handler, apply_terminal_font
├── ssh.c            SSH dialog (with password), ControlMaster (g_mkdtemp socket), SSH_ASKPASS, spawn_ssh_session, argv-based async SSH, connection feedback
└── indenter.c       EdIndenter GtkSourceIndenter — smart auto-indent (braces, continuation)
```

## Module Dependencies

```mermaid
graph LR
    UI["ui.c<br/>(main, CSS, menus,<br/>key bindings)"]
    ED["editor.c<br/>(tabs, file I/O,<br/>search, save)"]
    FB["file_browser.c<br/>(tree, CRUD,<br/>drag & drop)"]
    TM["terminal.c<br/>(VTE terminals)"]
    SSH["ssh.c<br/>(SSH connection,<br/>remote commands)"]
    IND["indenter.c<br/>(smart indent)"]
    HDR["ed.h<br/>(shared types)"]

    UI --> ED
    UI --> FB
    UI --> TM
    UI --> SSH
    ED --> SSH
    ED --> IND
    FB --> SSH
    FB --> ED

    HDR -.-> UI
    HDR -.-> ED
    HDR -.-> FB
    HDR -.-> TM
    HDR -.-> SSH
    HDR -.-> IND
```

## Menu Structure

- **File** — New File, Open File, Open Directory, Save, Save As, Close Tab
- **Edit** — Undo, Redo, Find, Find and Replace, Go to Line, Settings
- **View** — File Browser (toggle), Terminal (toggle)
- **SSH** — Connect, Disconnect

## Key Bindings

| Key | Action |
|-----|--------|
| Ctrl+S | Save |
| Ctrl+Shift+S | Save As |
| Ctrl+O | Open file |
| Ctrl+W | Close tab (with unsaved prompt) |
| Ctrl+T | New tab |
| Ctrl+F | Find |
| Ctrl+H | Find and Replace |
| Ctrl+G | Go to Line |
| Ctrl+Z | Undo |
| Ctrl+Shift+Z | Redo |
| Ctrl+Tab | Next tab |
| Ctrl+Shift+Tab | Previous tab |
| Ctrl+1 | Toggle file browser |
| Ctrl+2 | Toggle terminal |
| Ctrl++ | Increase font |
| Ctrl+- | Decrease font |
| Escape | Close search bar |
| Enter | Next match (in search) |
| Shift+Enter | Previous match (in search) |

## Search & Replace Flow

```mermaid
sequenceDiagram
    participant U as User
    participant UI as ui.c
    participant ED as editor.c
    participant SC as GtkSourceSearchContext

    U->>UI: Ctrl+F / Ctrl+H
    UI->>ED: show_search_bar() / show_replace_bar()
    ED->>ED: Reveal search bar, focus entry

    U->>UI: Type search text
    UI->>SC: set_search_text()
    UI->>ED: ensure_search_context() for all tabs
    SC-->>ED: notify::occurrences-count
    ED->>ED: update_match_count ("N of M")
    ED->>ED: redraw_match_overlays (yellow ticks)

    U->>ED: Enter (next) / Shift+Enter (prev)
    ED->>SC: forward_async() / backward_async()
    SC-->>ED: select match, scroll to it

    U->>ED: Replace / Replace All
    ED->>SC: replace() / replace_all()

    U->>ED: Escape
    ED->>ED: hide bar, clear highlights
```

## File Browser Operations

```mermaid
graph TD
    FB["File Browser"]

    FB --> Click["Single Click"]
    Click --> OpenFile["Open file in tab"]
    Click --> ToggleDir["Expand/collapse dir"]

    FB --> RightClick["Right Click"]
    RightClick --> CTX["Context Menu"]
    CTX --> NewFile["New File… → name dialog → create"]
    CTX --> NewFolder["New Folder… → name dialog → mkdir"]
    CTX --> Rename["Rename… → name dialog → mv"]
    CTX --> Delete["Delete → confirm dialog → rm"]

    FB --> DragDrop["Drag & Drop"]
    DragDrop --> Internal["Internal: drag item → drop on folder → move"]
    DragDrop --> External["External: drop from file manager → copy"]

    FB --> Refresh["inotify auto-refresh (local)<br/>manual refresh button"]
```

## SSH Architecture

```mermaid
sequenceDiagram
    participant U as User
    participant DLG as SSH Dialog
    participant SSH as ssh.c
    participant FS as File System
    participant TERM as Terminal

    U->>DLG: Enter host/port/user/password
    DLG->>SSH: create_askpass_script()<br/>(g_mkstemp + fchmod)
    SSH->>SSH: ssh_establish_master()<br/>(g_spawn_async: ssh -M -N)
    SSH->>SSH: poll_ssh_master_then_connect()<br/>(check socket every 300ms, 30s timeout)
    SSH-->>FS: refresh_file_browser()<br/>(ssh ls via ControlMaster)
    SSH-->>TERM: spawn_ssh_session()<br/>(ssh via ControlPath)

    Note over SSH: All subsequent operations<br/>multiplex over ControlMaster

    U->>FS: Open remote file
    FS->>SSH: ssh_run_async("cat path")
    SSH-->>FS: file contents

    U->>FS: Save remote file
    FS->>SSH: GSubprocess(ssh cat > path)<br/>stdin pipe with text

    U->>FS: File browser CRUD
    FS->>SSH: ssh_run("touch/mkdir/mv/rm path")
```

## File Change Detection

```mermaid
graph TD
    subgraph "Local Files"
        GFM["GFileMonitor<br/>(per tab)"]
        Changed["on_file_changed()"]
        GFM -->|CHANGED/CREATED| Changed
        Changed -->|"!modified"| Reload["Async reload<br/>g_file_load_contents_async()"]
    end

    subgraph "SSH Files"
        Poll["g_timeout_add(2000)<br/>on_ssh_poll_tick()"]
        Batch["Batched stat -c %Y<br/>(all open tabs, 1 SSH call)"]
        Compare{"mtime changed?"}
        SshReload["reload_tab_if_changed()<br/>ssh_run_async(cat)"]
        Poll --> Batch --> Compare
        Compare -->|Yes| SshReload
        Compare -->|No| Poll
    end
```

## Unsaved Changes Guard

```mermaid
graph TD
    CloseTab["Close Tab<br/>(Ctrl+W / X button)"] --> Modified{Modified?}
    Modified -->|No| CloseImmediate["close_tab_immediate()"]
    Modified -->|Yes| Dialog["GtkAlertDialog<br/>Save / Discard / Cancel"]
    Dialog -->|Save| HasPath{Has filepath?}
    HasPath -->|Yes| Save["save_current_tab()"] --> CloseImmediate
    HasPath -->|No| SaveAs["save_as_current_tab()<br/>(GtkFileDialog)"]
    Dialog -->|Discard| CloseImmediate
    Dialog -->|Cancel| DoNothing["Keep tab open"]

    CloseWindow["Close Window"] --> AnyUnsaved{Any unsaved?}
    AnyUnsaved -->|No| Destroy["gtk_window_destroy()"]
    AnyUnsaved -->|Yes| WinDialog["Save All / Discard All / Cancel"]
    WinDialog -->|Save All| SaveAll["Save each modified tab"] --> Destroy
    WinDialog -->|Discard All| Destroy
    WinDialog -->|Cancel| DoNothing2["Block close"]
```

## Key Design Decisions

- **Multi-file layout** — split by concern (ui, editor, file_browser, terminal, ssh)
- **GtkListView + GtkTreeListModel** — scalable tree for file browser with EdFileItem GObject
- **GtkSourceView** — line numbers, syntax highlighting, search context with highlight
- **GtkSourceSearchContext** — shared SearchSettings across tabs, lazy context creation per tab
- **SSH via ControlMaster + SSH_ASKPASS** — password entered in dialog, no terminal interaction; no `system()` calls
- **Shell argument safety** — all paths quoted via `g_shell_quote()`
- **Secure temp files** — askpass via `g_mkstemp()` + `fchmod()`
- **Lazy directory loading** — children populated on first expand
- **inotify auto-refresh** — debounced for local file browser
- **GFileMonitor** — per-tab local file monitoring, auto-reloads on external change
- **SSH file polling** — batched `stat -c %Y` every 2s for all open tabs, auto-reloads on mtime change
- **Targeted directory refresh** — CRUD/DnD refresh only affected directory, preserves tree expand state
- **SSH argv optimization** — `ssh_build_argv()` builds argv directly, no string→parse round-trip
- **Tab identity by page_widget** — GtkOverlay wrapping scrolled window, safe after reordering
- **Unsaved changes guard** — GtkAlertDialog on tab close and window close
- **Save As** — GtkFileDialog for untitled or explicit Ctrl+Shift+S
- **Find & Replace** — GtkRevealer overlay with search/replace entries, async forward/backward
- **Scrollbar match marks** — GtkDrawingArea overlay with cairo yellow ticks, cached match lines (O(1) draw)
- **Settings persistence** — `~/.config/ed/settings.ini` via GKeyFile, loaded at startup, saved on Apply
- **Undo/Redo** — GTK4 native `gtk_text_buffer_undo/redo`
- **SSH socket security** — `g_mkdtemp()` random directory for ControlMaster socket
- **SSH connection feedback** — animated "Connecting..." in file browser header during connection
- **External drop safety** — no-overwrite policy (local: `G_FILE_COPY_NONE`, SSH: `test -e` check)
- **File browser CRUD** — right-click context menu with name dialog for create/rename, confirm for delete
- **Drag & drop** — internal move (DragSource/DropTarget per row), external copy (GdkFileList)
- **CSS theming** — light theme, all colors in CSS providers
- **Smart indenter** — GtkSourceIndenter for brace blocks and continuation lines
- **Large file protection** — disables highlighting >10 MB, refuses to open >50 MB
