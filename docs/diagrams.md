# Diagrams

## Application Overview

```mermaid
graph TB
    subgraph "ed — GTK4 IDE"
        direction TB
        Menu["Menu Bar<br/>File | Edit | View | SSH"]

        subgraph Panels["Three-Panel Layout"]
            direction LR
            FB["File Browser<br/>• Tree view<br/>• CRUD context menu<br/>• Drag & drop<br/>• inotify refresh<br/>• Git status colors"]
            subgraph Right["Editor + Terminal"]
                direction TB
                Editor["Tabbed Editor<br/>• GtkSourceView<br/>• Find & Replace<br/>• Global Search<br/>• Word completion<br/>• Undo / Redo<br/>• Go to Line<br/>• Match highlights<br/>• Save / Save As<br/>• Split view<br/>• Mmap huge files"]
                Term["Tabbed Terminals<br/>• VTE shells<br/>• Local / SSH"]
            end
        end

        StatusBar["Status Bar — Ln:Col | Language"]
    end

    SSH["SSH ControlMaster<br/>Remote files & terminal"]
    Session["Session Restore<br/>~/.config/ed/session.ini"]
    Theme["Dark / Light Theme"]

    SSH -.-> FB
    SSH -.-> Editor
    SSH -.-> Term
    Session -.-> Editor
    Theme -.-> Panels
```

## Data Flow: File Open → Edit → Save

```mermaid
sequenceDiagram
    participant U as User
    participant FB as File Browser
    participant ED as Editor
    participant FS as File System / SSH

    U->>FB: Click file
    FB->>ED: open_file_in_tab(path)
    ED->>ED: stat() → size check
    alt > 50 MB
        ED->>ED: open_huge_file_in_tab()<br/>(mmap virtual viewer)
    else Normal
        ED->>ED: add_new_tab() + "Loading…"
        ED->>FS: Streamed read (64KB chunks)<br/>local or SSH
        FS-->>ED: file chunks
        ED->>ED: Set buffer, detect language,<br/>clear modified flag
    end

    U->>ED: Edit text
    ED->>ED: on_buffer_changed()<br/>modified = TRUE, update tab label "●"

    U->>ED: Ctrl+S
    ED->>ED: save_current_tab()
    alt No filepath (untitled)
        ED->>ED: save_as_current_tab()<br/>GtkFileDialog
    else Local file
        ED->>FS: g_file_set_contents()
    else SSH file
        ED->>FS: GSubprocess(ssh cat > path)<br/>stdin pipe
    end
    ED->>ED: modified = FALSE, update label
```

## Tab Lifecycle

```mermaid
stateDiagram-v2
    [*] --> Created: add_new_tab()
    Created --> Loaded: finish_load_into_tab()
    Loaded --> Modified: on_buffer_changed()
    Modified --> Saved: save_current_tab()
    Saved --> Modified: on_buffer_changed()

    Modified --> ClosePrompt: close_tab_with_confirm()
    ClosePrompt --> Saved: User clicks "Save"
    Saved --> Closed: close_tab_immediate()
    ClosePrompt --> Closed: User clicks "Discard"
    ClosePrompt --> Modified: User clicks "Cancel"

    Loaded --> Closed: close (not modified)
    Closed --> [*]

    note right of Created: Word completion<br/>registered here
    note right of Closed: Word completion<br/>unregistered, mmap cleanup
```

## File Browser Tree Model

```mermaid
graph TD
    RootStore["GListStore<br/>(file_store)"]
    TreeModel["GtkTreeListModel<br/>(tree_model)"]
    Selection["GtkSingleSelection"]
    ListView["GtkListView<br/>(file_tree)"]

    RootStore --> TreeModel
    TreeModel --> Selection
    Selection --> ListView

    TreeModel -->|create_children_model| ChildStore["GListStore<br/>(item->children)"]

    subgraph "EdFileItem"
        Item["icon, name, path<br/>is_dir, loaded<br/>children (lazy)"]
    end

    RootStore -->|contains| Item
    ChildStore -->|contains| Item

    subgraph "Per-Row in factory_bind"
        DragSource["GtkDragSource<br/>(all items)"]
        DropTarget["GtkDropTarget<br/>(folders only)"]
        GitColor["Git status CSS class<br/>(M/A/?/D colors)"]
    end

    ListView -->|factory bind| DragSource
    ListView -->|factory bind| DropTarget
    ListView -->|factory bind| GitColor

    subgraph "Git Status (async)"
        GitRoot["git rev-parse --show-toplevel"]
        GitStatus["git status --porcelain"]
        GitHash["GHashTable<br/>path → status char"]
    end

    GitRoot --> GitStatus --> GitHash
    GitHash -->|lookup in bind| GitColor
```

## Search Architecture

```mermaid
graph TD
    Settings["GtkSourceSearchSettings<br/>(shared, 1 instance)"]

    subgraph "Per Tab"
        CTX["GtkSourceSearchContext<br/>(lazy, per tab)"]
        Buffer["GtkSourceBuffer"]
        Overlay["GtkDrawingArea<br/>(match marks)"]
    end

    Settings --> CTX
    CTX --> Buffer
    CTX -->|occurrences-count| UpdateCount["update_match_count()<br/>'N of M'"]
    CTX -->|occurrences-count| Redraw["redraw_match_overlays()"]
    Redraw -->|rebuild_match_lines_cache| Cache["int[] match_lines<br/>(cached line numbers)"]
    Cache --> Overlay

    subgraph "Search Bar (GtkRevealer)"
        FindEntry["Find entry"]
        ReplaceEntry["Replace entry<br/>(hidden until Ctrl+H)"]
        CountLabel["Count label"]
        NavButtons["Prev / Next / Close"]
        ReplaceButtons["Replace / Replace All"]
    end

    FindEntry -->|changed| Settings
    CountLabel --> UpdateCount
    NavButtons -->|forward/backward_async| CTX
    ReplaceButtons -->|replace/replace_all| CTX
```

## Global Search

```mermaid
graph TD
    Entry["Global search entry<br/>(Ctrl+Shift+F)"]
    GTask["GTask background thread<br/>grep -rn pattern ."]
    Results["GtkListBox results<br/>(file:line clickable rows)"]
    Open["open_file_in_tab() + scroll to line"]

    Entry -->|Enter| GTask
    GTask -->|on_global_search_finish| Results
    Results -->|row-activated| Open
```

## SSH Connection Flow

```mermaid
graph TD
    Dialog["SSH Dialog<br/>host, port, user, password"]
    Askpass["create_askpass_script()<br/>g_mkstemp + fchmod"]
    SocketDir["g_mkdtemp(/tmp/ed-ssh-XXXXXX)<br/>socket = dir/ctl"]
    Master["ssh -M -N -o ControlMaster=yes<br/>(background, via g_spawn_async)"]
    Poll["poll_ssh_master_then_connect()<br/>exponential backoff: 100ms → 2s cap"]
    Feedback["Header: 'Connecting...'<br/>(animated dots)"]
    Timeout{"> 30s?"}
    Connected["Connected"]

    Dialog --> Askpass --> SocketDir --> Master --> Poll
    Poll --> Feedback
    Feedback --> Timeout
    Timeout -->|Yes| Fail["Header: 'Connection failed'<br/>cleanup"]
    Timeout -->|No| SocketExists{"Socket exists?"}
    SocketExists -->|No| Poll
    SocketExists -->|Yes| Connected

    Connected --> Multiplex["All operations via ControlPath"]
    Multiplex --> FileBrowser["ssh ls (file listing)"]
    Multiplex --> FileRead["ssh cat (file read)"]
    Multiplex --> FileWrite["ssh cat > (file save)"]
    Multiplex --> CRUD["ssh touch/mkdir/mv/rm"]
    Multiplex --> Terminal["SSH terminal session"]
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
        RemoteStat -->|"≤ 50 MB"| RemoteStream["ssh_spawn_for_stdout<br/>chunked 64KB reading"]
    end

    subgraph "Mmap Virtual Viewer"
        MmapFile["mmap() whole file"]
        LineIndex["Build line offset index"]
        Viewport["Load 500-line window<br/>around scroll position"]
        Scroll["vadjustment changed<br/>→ reload visible window"]
    end

    Mmap --> MmapFile --> LineIndex --> Viewport
    Viewport --> Scroll --> Viewport
```

## File Change Detection

```mermaid
graph TD
    subgraph "Local Files — GFileMonitor"
        Open["open_file_in_tab()"]
        Monitor["setup_file_monitor()<br/>GFileMonitor per tab"]
        Event["on_file_changed()"]
        LReload["finish_load_into_tab()"]

        Open --> Monitor
        Monitor -->|"CHANGED / CREATED"| Event
        Event -->|"!modified"| LReload
        Event -->|"modified"| Skip["Skip (unsaved changes)"]
    end

    subgraph "SSH Files — Exponential Backoff Polling"
        Connect["SSH Connected"]
        Timer["Exponential backoff<br/>(100ms → 200 → 400 → ... → 2000ms cap)"]
        Collect["Collect all open tabs<br/>with filepaths"]
        Batch["Single SSH call:<br/>stat -c %Y file1; stat -c %Y file2; ..."]
        Parse["on_ssh_batch_stat_finish()<br/>parse mtime per line"]
        Check{"mtime != old_mtime<br/>& !modified?"}
        SReload["reload_tab_if_changed()<br/>ssh_run_async(cat file)"]

        Connect --> Timer --> Collect --> Batch --> Parse --> Check
        Check -->|Yes| SReload
        Check -->|No| Timer
    end
```

## Session Restore

```mermaid
graph LR
    Close["Window Close<br/>(any path)"] -->|save_session| Session["~/.config/ed/session.ini"]
    Session --> Data["[session]<br/>count=N<br/>tab0=filepath<br/>tab0-line=L<br/>tab0-col=C<br/>active=idx"]
    Startup["activate()"] -->|restore_session| Session
    Session --> Actions["Reopen tabs<br/>Restore cursor positions<br/>Set active tab"]
```

## Split View

```mermaid
graph TD
    Toggle["Ctrl+\\ (vertical)<br/>Ctrl+Shift+\\ (horizontal)"]
    Check{"split_paned<br/>exists?"}
    Toggle --> Check
    Check -->|No| Create["Create GtkPaned<br/>Move notebook into start<br/>Create 2nd GtkSourceView<br/>on same buffer"]
    Check -->|Yes| Destroy["Remove paned<br/>Restore notebook<br/>as direct child"]
```

## SSH Command Pipeline

```mermaid
graph LR
    subgraph "Before (string round-trip)"
        B1["ssh_build_cmd()<br/>→ string"] --> B2["g_shell_parse_argv()<br/>→ argv"] --> B3["g_spawn"]
    end

    subgraph "After (direct argv)"
        A1["ssh_build_argv()<br/>→ argv"] --> A2["g_spawn_sync /<br/>g_subprocess_launcher_spawnv"]
    end
```

## Drag & Drop Flows

```mermaid
graph LR
    subgraph "Internal (Move)"
        DragItem["Drag file/folder<br/>(GtkDragSource)"]
        DropFolder["Drop on folder<br/>(GtkDropTarget)"]
        Move["g_file_move() / ssh mv"]
    end
    DragItem --> DropFolder --> Move

    subgraph "External (Copy)"
        ExtFiles["Files from<br/>file manager"]
        DropTree["Drop on file tree<br/>(GtkDropTarget<br/>GDK_TYPE_FILE_LIST)"]
        Copy["copy_recursive() /<br/>ssh upload"]
    end
    ExtFiles --> DropTree --> Copy

    Move --> Refresh["refresh_dir_by_path()<br/>(targeted refresh)"]
    Copy -->|"skip existing"| Refresh
```

## Window Close Guard

```mermaid
graph TD
    Close["Window close-request"]
    Check{"Any modified tabs?"}
    Check -->|No| Save["save_session()"] --> Allow["Allow close"]
    Check -->|Yes| Dialog["GtkAlertDialog"]
    Dialog -->|Save All| SaveLoop["For each modified tab:<br/>save_current_tab()"]
    SaveLoop --> SaveSession["save_session()"] --> Destroy["gtk_window_destroy()"]
    Dialog -->|Discard All| SaveSession2["save_session()"] --> Destroy2["gtk_window_destroy()"]
    Dialog -->|Cancel| Block["Return TRUE<br/>(block close)"]
```

## Settings Persistence

```mermaid
graph LR
    Startup["main()"] -->|load_settings| INI["~/.config/ed/settings.ini<br/>(GKeyFile)"]
    INI --> Defaults["Override defaults:<br/>fonts, sizes, scheme,<br/>line numbers, line height,<br/>highlight current line,<br/>dark mode, debounce"]

    Settings["Settings Dialog<br/>Apply"] -->|save_settings| INI
```

## Theme System

```mermaid
graph TD
    CSS["load_css(dark)"]
    CSS --> Structural["CSS_STRUCTURAL<br/>(shared layout rules)"]
    CSS --> Colors{"dark_mode?"}
    Colors -->|Yes| Dark["CSS_DARK<br/>(One Dark colors)"]
    Colors -->|No| Light["CSS_LIGHT<br/>(Light theme colors)"]

    Settings["Settings → Dark mode toggle"] -->|"load_css + apply_style_scheme"| CSS
    Startup["activate()"] -->|"load_css(app->dark_mode)"| CSS
```

## Markdown Preview

```mermaid
graph TD
    Toggle["Ctrl+M on .md file"]
    Available{"md_preview_available()?<br/>(dlopen webkit)"}
    Toggle --> Available
    Available -->|No| Warn["g_warning:<br/>install libwebkitgtk-6.0"]
    Available -->|Yes| HasPreview{"MdPreviewTab exists<br/>for this tab?"}
    HasPreview -->|Yes| Close["md_close_preview()<br/>Remove notebook page<br/>Disconnect buffer signal"]
    HasPreview -->|No| Create["Create MdPreviewTab<br/>WebKitWebView (HW accel off)"]
    Create --> NewTab["New notebook tab<br/>'Preview: filename'<br/>GtkBox → WebKitWebView"]
    NewTab --> Render["md_update_preview_tab()"]

    subgraph "Render Pipeline (with math protection)"
        GetText["Get buffer text"]
        Protect["protect_math()<br/>$$...$$ → placeholder<br/>$...$ → placeholder"]
        GetText --> Protect
        Protect --> Tables["convert_tables()<br/>GFM | tables | → HTML"]
        Tables --> Convert{"libcmark<br/>loaded?"}
        Convert -->|Yes| Cmark["cmark_markdown_to_html()"]
        Convert -->|No| Fallback["basic_md_to_html()<br/>(regex-based)"]
        Cmark --> Restore["restore_math()<br/>placeholders → katex spans"]
        Fallback --> Restore
        Restore --> Mermaid["convert_mermaid_blocks()"]
        Mermaid --> Template["Wrap in HTML template<br/>(KaTeX + mermaid.js CDN)"]
        Template --> KaTeX["JS: katex.render() on<br/>.katex-display / .katex-inline"]
        KaTeX --> Load["webkit_web_view_load_html()"]
    end

    Render --> GetText

    subgraph "Live Updates"
        BufChange["buffer 'changed' signal"]
        Debounce["500ms debounce timer"]
        BufChange --> Debounce --> Render
    end

    subgraph "Zoom (Ctrl+±)"
        Zoom["md_zoom()"]
        ZoomProp["g_object_set(webview,<br/>'zoom-level', ±0.1)"]
        Zoom --> ZoomProp
    end
```

## SSH Directory Load Queue

```mermaid
graph TD
    Expand["User expands remote directory"]
    Queue{"ssh_dir_active < 4?"}
    Expand --> Queue
    Queue -->|Yes| Run["ssh_run_async(ls -1paL)<br/>ssh_dir_active++"]
    Queue -->|No| Enqueue["g_queue_push_tail(job)"]
    Run --> Finish["on_queued_remote_dir_finish()<br/>ssh_dir_active--"]
    Finish --> Next["ssh_dir_run_next()<br/>pop from queue, run"]
    Next --> Run
```

## Layout Persistence

```mermaid
graph LR
    Close["Window Close"] -->|save_session| Layout["session.ini [layout]<br/>window-width, window-height<br/>outer-paned, inner-paned"]
    Startup["activate()"] -->|restore_session| Layout
    Layout --> Apply["gtk_window_set_default_size<br/>gtk_paned_set_position"]

    Settings["Settings Dialog<br/>Apply"] -->|save_settings| View["settings.ini [view]<br/>show-browser, show-terminal"]
    View --> Visibility["gtk_widget_set_visible<br/>(file_panel, term_box)"]
```

## SSH Connection Bookmarks

```mermaid
graph TD
    Dialog["SSH Dialog"]
    Dropdown["GtkDropDown<br/>'New connection...' + saved"]
    Dialog --> Dropdown

    Dropdown -->|"Select saved"| Fill["Auto-fill host/port/user<br/>Focus password field"]
    Dropdown -->|"New connection..."| Empty["Empty form"]

    Connect["Connect button"]
    Fill --> Connect
    Empty --> Connect

    Connect --> Save["save_connection_if_new()<br/>~/.config/ed/connections.ini"]
    Save --> SSH["Establish SSH connection"]

    Delete["Delete button"] --> Remove["Remove from connections.ini"]
    Remove --> Reopen["Reopen dialog"]
```
