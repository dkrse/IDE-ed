# Architecture

## Overview

ed is a modular GTK4 IDE written in C, split across 8 source files with a shared header. It features three panels: file browser, tabbed text editor (GtkSourceView), and tabbed VTE terminal. It supports SSH remote editing with password-based authentication and saved connection bookmarks, session restore, git status integration, global search, word completion, dark/light theme, split view, and markdown preview with KaTeX math and mermaid diagrams.

## Layout

```
┌─────────────────────────────────────────────────────────────┐
│ Menu: [File] [Edit] [View] [SSH]                            │
├──────────┬──────────────────────────────────────────────────┤
│ File     │  ┌─ GtkBox (editor_overlay) ─────────────────────┐
│ Browser  │  │  GtkOverlay                                   │
│          │  │  │ GtkRevealer (search bar + replace bar)     │
│ GtkList  │  │  │ GtkNotebook (tabbed editor)                │
│ View     │  │  │   GtkOverlay (page_widget per tab)         │
│          │  │  │     GtkScrolledWindow → GtkSourceView      │
│ git      │  │  │     GtkDrawingArea (match marks overlay)   │
│ status   │  │  │ [GtkPaned — split view, optional]          │
│ colors   │  │  │ GtkBox (MdPreviewTab — separate tab)       │
│          │  │  │   WebKitWebView (dlopen, zoom Ctrl+±)      │
│          │  │  GtkRevealer (global search panel)            │
│          │  │    Entry + ListBox results                     │
│ right-   │  └───────────────────────────────────────────────┘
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
    FileScrolled --> FileTree["GtkListView<br/>(file_tree)<br/>+ git status colors"]
    FileTree --> ContextMenu["GtkPopover<br/>(context menu)"]

    InnerPaned --> EditorBox["GtkBox<br/>(editor_overlay)"]
    InnerPaned --> TermBox["Terminal Panel"]

    EditorBox --> NbOverlay["GtkOverlay"]
    EditorBox --> GlobalSearch["GtkRevealer<br/>(global search)"]
    GlobalSearch --> GSEntry["Search entry"]
    GlobalSearch --> GSResults["GtkListBox<br/>(results)"]

    NbOverlay --> Notebook["GtkNotebook<br/>(notebook)"]
    NbOverlay --> RevealerWrap["Search Revealer"]
    RevealerWrap --> SearchBar["Find entry + count + nav"]
    RevealerWrap --> ReplaceBar["Replace entry + buttons"]

    Notebook --> PageWidget["GtkOverlay<br/>(page_widget)"]
    PageWidget --> Scrolled["GtkScrolledWindow"]
    PageWidget --> MatchOverlay["GtkDrawingArea<br/>(match marks)"]
    Scrolled --> SourceView["GtkSourceView<br/>+ word completion"]

    PageWidget -.->|"md preview"| MdPaned["GtkPaned<br/>(md_paned)"]
    MdPaned --> MdScrolled["GtkScrolledWindow"]
    MdPaned --> MdWebView["WebKitWebView<br/>(dlopen, KaTeX+mermaid)"]

    NbOverlay -.->|"split view"| SplitPaned["GtkPaned<br/>(split_paned)"]
    SplitPaned --> Notebook2["GtkNotebook"]
    SplitPaned --> SplitScroll["GtkScrolledWindow"]
    SplitScroll --> SplitView["GtkSourceView<br/>(same buffer)"]

    TermBox --> TermNotebook["GtkNotebook<br/>(term_notebook)"]
    TermNotebook --> VTE["VteTerminal"]
```

## Source Structure

```
src/
├── ed.h             Shared header (EdApp, TabInfo, EdFileItem, EdIndenter, forward declarations)
├── ui.c             CSS (light+dark themes), menubar, key bindings, settings dialog/persistence, session save/restore, Go-to-Line, search bar UI, status bar, activate, main
├── editor.c         Tab management, file I/O (streamed + mmap), GtkSourceView, search/replace, Save As, unsaved changes, file monitoring, SSH polling, global search, split view, word completion, tab context menu
├── file_browser.c   EdFileItem GObject, GtkTreeListModel, populate local/remote (async), inotify, CRUD, drag & drop, git status integration
├── terminal.c       Tabbed VTE terminals, spawn shell, child-exited handler, apply_terminal_font
├── ssh.c            SSH dialog (with password + bookmarks), ControlMaster (g_mkdtemp socket), SSH_ASKPASS, spawn_ssh_session, argv-based async SSH, connection feedback, exponential backoff polling
├── indenter.c       EdIndenter GtkSourceIndenter — smart auto-indent (braces, continuation)
└── markdown.c       Markdown preview in separate tabs (MdPreviewTab), dlopen (WebKitGTK 6.0 + libcmark optional), GFM table conversion, math protection for multiline LaTeX, KaTeX rendering via explicit spans, mermaid diagrams, zoom, debounced live preview
```

## Module Dependencies

```mermaid
graph LR
    UI["ui.c<br/>(main, CSS, menus,<br/>key bindings, session)"]
    ED["editor.c<br/>(tabs, file I/O,<br/>search, split, completion)"]
    FB["file_browser.c<br/>(tree, CRUD,<br/>DnD, git status)"]
    TM["terminal.c<br/>(VTE terminals)"]
    SSH["ssh.c<br/>(SSH connection,<br/>remote commands,<br/>bookmarks)"]
    IND["indenter.c<br/>(smart indent)"]
    MD["markdown.c<br/>(preview, KaTeX,<br/>mermaid, dlopen)"]
    HDR["ed.h<br/>(shared types)"]

    UI --> ED
    UI --> FB
    UI --> TM
    UI --> SSH
    UI --> MD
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
    HDR -.-> MD
```

## Menu Structure

- **File** — New File, Open File, Open Directory, Save, Save As, Close Tab
- **Edit** — Undo, Redo, Find, Find and Replace, Go to Line, Settings
- **View** — File Browser (toggle), Terminal (toggle)
- **SSH** — Connect (with saved bookmarks), Disconnect

## Key Bindings

| Key | Action |
|-----|--------|
| Ctrl+S | Save |
| Ctrl+Shift+S | Save As |
| Ctrl+O | Open file |
| Ctrl+W | Close tab (with unsaved prompt) |
| Ctrl+T | New tab |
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
| Ctrl++ | Increase font |
| Ctrl+- | Decrease font |
| Ctrl+\ | Toggle vertical split view |
| Ctrl+Shift+\ | Toggle horizontal split view |
| Ctrl+M | Toggle markdown preview (for .md files) |
| Escape | Close search bar / global search |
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

## Global Search Flow

```mermaid
sequenceDiagram
    participant U as User
    participant UI as ui.c
    participant ED as editor.c
    participant FS as File System

    U->>UI: Ctrl+Shift+F
    UI->>ED: show_global_search()
    ED->>ED: Reveal global search panel

    U->>ED: Type pattern + Enter
    ED->>FS: GTask: grep -rn pattern . (background thread)
    FS-->>ED: on_global_search_finish()
    ED->>ED: Populate GtkListBox with file:line results

    U->>ED: Click result row
    ED->>ED: open_file_in_tab(filepath)
    ED->>ED: Place cursor at line, scroll to it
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
    FB --> GitStatus["Git status colors<br/>(async git status --porcelain)"]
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
    SSH->>SSH: poll_ssh_master_then_connect()<br/>(exponential backoff: 100ms→2s, 30s timeout)
    SSH-->>FS: refresh_file_browser()<br/>(ssh ls via ControlMaster)
    SSH-->>TERM: spawn_ssh_session()<br/>(ssh via ControlPath)

    Note over SSH: All subsequent operations<br/>multiplex over ControlMaster

    U->>FS: Open remote file
    FS->>SSH: stat -c %s (size check)
    SSH-->>FS: file size
    FS->>SSH: ssh_spawn_for_stdout("cat path")<br/>(streamed 64KB chunks)
    SSH-->>FS: file contents (chunked)

    U->>FS: Save remote file
    FS->>SSH: GSubprocess(ssh cat > path)<br/>stdin pipe with text

    U->>FS: File browser CRUD
    FS->>SSH: ssh_run("touch/mkdir/mv/rm path")
```

## File Loading Pipeline

```mermaid
graph TD
    Open["open_file_in_tab()"]
    StatSize{"stat() file size"}

    StatSize -->|"> 50 MB"| Mmap["open_huge_file_in_tab()<br/>mmap + line index<br/>500-line viewport window"]
    StatSize -->|"10–50 MB"| StreamLarge["Streamed load (64KB chunks)<br/>+ deferred highlighting"]
    StatSize -->|"< 10 MB"| StreamNormal["Streamed load (64KB chunks)<br/>+ full highlighting"]

    subgraph "SSH Files"
        RemoteStat["async stat -c %s"]
        RemoteStat -->|"> 50 MB"| Reject["Reject (too large)"]
        RemoteStat -->|"10–50 MB"| RemoteStream["ssh_spawn_for_stdout<br/>chunked reading"]
        RemoteStat -->|"< 10 MB"| RemoteStream
    end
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
        Poll["Exponential backoff timer<br/>(100ms→2s cap)"]
        Batch["Batched stat -c %Y<br/>(all open tabs, 1 SSH call)"]
        Compare{"mtime changed?"}
        SshReload["reload_tab_if_changed()<br/>ssh_run_async(cat)"]
        Poll --> Batch --> Compare
        Compare -->|Yes| SshReload
        Compare -->|No| Poll
    end
```

## Session Restore

```mermaid
graph LR
    Close["Window Close"] -->|save_session| Session["~/.config/ed/session.ini<br/>(tab paths, cursor pos, active tab)"]
    Startup["activate()"] -->|restore_session| Session
    Session --> OpenTabs["Reopen tabs<br/>Restore cursors<br/>Restore active tab"]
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
    AnyUnsaved -->|No| SaveSession["save_session()"] --> Destroy["gtk_window_destroy()"]
    AnyUnsaved -->|Yes| WinDialog["Save All / Discard All / Cancel"]
    WinDialog -->|Save All| SaveAll["Save each modified tab"] --> SaveSession
    WinDialog -->|Discard All| SaveSession
    WinDialog -->|Cancel| DoNothing2["Block close"]
```

## Key Design Decisions

- **Multi-file layout** — split by concern (ui, editor, file_browser, terminal, ssh)
- **GtkListView + GtkTreeListModel** — scalable tree for file browser with EdFileItem GObject
- **GtkSourceView** — line numbers, syntax highlighting, search context with highlight
- **GtkSourceSearchContext** — shared SearchSettings across tabs, lazy context creation per tab
- **GtkSourceCompletionWords** — word completion from all open buffers, shared provider instance
- **SSH via ControlMaster + SSH_ASKPASS** — password entered in dialog, no terminal interaction; no `system()` calls
- **Shell argument safety** — all paths quoted via `g_shell_quote()`
- **Secure temp files** — askpass via `g_mkstemp()` + `fchmod()`
- **Lazy directory loading** — children populated on first expand
- **Async local dir scan** — GTask background thread for directory population
- **inotify auto-refresh** — debounced for local file browser (configurable delay)
- **GFileMonitor** — per-tab local file monitoring, auto-reloads on external change
- **SSH file polling** — exponential backoff (100ms→2s), batched `stat -c %Y` for all open tabs
- **SSH file size check** — async stat before remote reads, rejects >50 MB
- **Targeted directory refresh** — CRUD/DnD refresh only affected directory, preserves tree expand state
- **SSH argv optimization** — `ssh_build_argv()` builds argv directly, no string→parse round-trip
- **Tab identity by page_widget** — GtkOverlay wrapping scrolled window, safe after reordering
- **Hash map tab lookup** — `GHashTable` for O(1) widget→TabInfo lookups
- **Streamed file loading** — 64 KB chunked reads for local and SSH files, with progress display
- **Mmap virtual viewer** — files >50 MB via mmap + windowed 500-line viewport
- **Incremental highlighting** — deferred for large files (>10 MB)
- **Unsaved changes guard** — GtkAlertDialog on tab close and window close
- **Save As** — GtkFileChooserDialog for untitled or explicit Ctrl+Shift+S
- **Find & Replace** — GtkRevealer overlay with search/replace entries, async forward/backward
- **Global search** — grep across files in background thread, clickable results panel
- **Scrollbar match marks** — GtkDrawingArea overlay with cairo yellow ticks, cached match lines (O(1) draw)
- **Session restore** — `~/.config/ed/session.ini` saves/restores tabs, cursor positions, active tab
- **Settings persistence** — `~/.config/ed/settings.ini` via GKeyFile, loaded at startup, saved on Apply
- **Dark/Light theme** — CSS variants with live toggle in Settings, persisted
- **Split view** — GtkPaned wrapping notebook + second GtkSourceView on same buffer
- **Git status** — async `git status --porcelain`, colored labels in file browser (M/A/?/D)
- **Undo/Redo** — GTK4 native `gtk_text_buffer_undo/redo`
- **SSH socket security** — `g_mkdtemp()` random directory for ControlMaster socket
- **SSH connection feedback** — animated "Connecting..." in file browser header during connection
- **SSH connection bookmarks** — saved to `~/.config/ed/connections.ini` (without password), dropdown in SSH dialog
- **External drop safety** — no-overwrite policy (local: `G_FILE_COPY_NONE`, SSH: `test -e` check)
- **File browser CRUD** — right-click context menu with name dialog for create/rename, confirm for delete
- **Drag & drop** — internal move (DragSource/DropTarget per row), external copy (GdkFileList)
- **Smart indenter** — GtkSourceIndenter for brace blocks and continuation lines
- **Markdown preview** — WebKitGTK 6.0 via `dlopen` (optional runtime dependency), KaTeX for math formulas, mermaid.js for diagrams
- **Markdown fallback** — basic regex-based MD→HTML converter when libcmark is not installed
- **Markdown debounce** — 500ms debounced live preview updates on buffer changes
- **Markdown tab icon** — eye icon button in tab label for `.md` files to toggle preview
- **Dynamic library loading** — `dlopen`/`dlsym` for WebKitGTK and libcmark avoids compile-time dependencies
- **Fast file dialogs** — `GtkFileChooserDialog` (deprecated but instant) instead of portal-based `GtkFileDialog`
- **SSH remote directory opening** — custom dialog with path entry and `test -d` verification
- **SSH directory load queue** — max 4 concurrent SSH directory listings to avoid channel exhaustion
- **SSH ControlPersist** — `ControlPersist=yes` for reliable ControlMaster connections
- **Panel visibility** — show/hide file browser and terminal via Settings, persisted in `[view]` section
- **Layout persistence** — window size and paned positions saved/restored via `[layout]` in `session.ini`
- **Highlight current line** — native `gtk_source_view_set_highlight_current_line()`, toggle in Settings, persisted
- **SSH port validation** — `g_ascii_strtoll()` + range 1–65535 instead of `atoi()`
- **Secure temp paths** — `g_get_tmp_dir()` instead of hardcoded `/tmp`
- **Mmap error handling** — `MAP_FAILED` shows error in tab with `errno` message
- **Async mmap line index** — GTask worker thread prevents UI freeze on huge files
