# Diagrams

## Application Overview

```mermaid
graph TB
    subgraph "ed — GTK4 IDE"
        direction TB
        Menu["Menu Bar<br/>File | Edit | View | SSH"]

        subgraph Panels["Three-Panel Layout"]
            direction LR
            FB["File Browser<br/>• Tree view<br/>• CRUD context menu<br/>• Drag & drop<br/>• inotify refresh"]
            subgraph Right["Editor + Terminal"]
                direction TB
                Editor["Tabbed Editor<br/>• GtkSourceView<br/>• Find & Replace<br/>• Match highlights<br/>• Save / Save As"]
                Term["Tabbed Terminals<br/>• VTE shells<br/>• Local / SSH"]
            end
        end

        StatusBar["Status Bar — Language"]
    end

    SSH["SSH ControlMaster<br/>Remote files & terminal"]
    SSH -.-> FB
    SSH -.-> Editor
    SSH -.-> Term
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
    ED->>ED: add_new_tab() + "Loading…"
    ED->>FS: g_file_load_contents_async()<br/>or ssh_run_async("cat path")
    FS-->>ED: file contents
    ED->>ED: Set buffer, detect language,<br/>clear modified flag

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

    subgraph "Per-Row Controllers"
        DragSource["GtkDragSource<br/>(all items)"]
        DropTarget["GtkDropTarget<br/>(folders only)"]
    end

    ListView -->|factory bind| DragSource
    ListView -->|factory bind| DropTarget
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
    CTX -->|occurrences-count| Redraw["redraw_match_overlays()<br/>yellow ticks"]
    Redraw --> Overlay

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

## SSH Connection Flow

```mermaid
graph TD
    Dialog["SSH Dialog<br/>host, port, user, password"]
    Askpass["create_askpass_script()<br/>g_mkstemp + fchmod"]
    Master["ssh -M -N -o ControlMaster=yes<br/>(background, via g_spawn_async)"]
    Poll["poll_ssh_master_then_connect()<br/>check socket every 300ms"]
    Timeout{"> 30s?"}
    Connected["Connected"]

    Dialog --> Askpass --> Master --> Poll
    Poll --> Timeout
    Timeout -->|Yes| Fail["Cleanup + warning"]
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

    Move --> Refresh["refresh_file_browser()"]
    Copy --> Refresh
```

## Window Close Guard

```mermaid
graph TD
    Close["Window close-request"]
    Check{"Any modified tabs?"}
    Check -->|No| Allow["Allow close"]
    Check -->|Yes| Dialog["GtkAlertDialog"]
    Dialog -->|Save All| SaveLoop["For each modified tab:<br/>save_current_tab()"]
    SaveLoop --> Destroy["gtk_window_destroy()"]
    Dialog -->|Discard All| Destroy
    Dialog -->|Cancel| Block["Return TRUE<br/>(block close)"]
```
