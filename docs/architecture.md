# Architecture

## Overview

ed is a single-file GTK4 IDE (~1350 lines of C) with three panels: file browser, tabbed text editor, and VTE terminal. It supports SSH remote editing.

## Layout

```
┌─────────────────────────────────────────────┐
│ Toolbar: [Files] [Terminal]    [SSH] [Disc.] │
├──────────┬──────────────────────────────────┤
│ File     │  GtkNotebook (tabbed editor)     │
│ Browser  │    GtkTextView per tab           │
│          │                                  │
│ GtkTree  ├──────────────────────────────────┤
│ View     │  VteTerminal                     │
└──────────┴──────────────────────────────────┘
```

- **Outer GtkPaned** (horizontal) — file browser | right panel
- **Inner GtkPaned** (vertical) — editor notebook | terminal

## Source Structure

```
ed.c
├── Types           EdApp, TabInfo structs
├── SSH helpers      ssh_build_cmd, ssh_run, ssh_stop_master, poll_ssh_master_ready
├── Helpers          get_tab, get_current_tab, update_tab_label
├── Tab management   add_new_tab, close_current_tab
├── File I/O         open_file_in_tab, open_remote_file_in_tab, save_current_tab
├── File Browser     populate_file_tree, populate_file_tree_remote, tree signals
├── Terminal         spawn_local_shell, spawn_ssh_session, child_exited handler
├── SSH Dialog       show_ssh_dialog, on_ssh_dialog_response
├── Toolbar          toggle callbacks, disconnect
├── Font zoom        apply_editor_font_size
├── Key bindings     Ctrl+S/O/W/T/1/2/+/-
├── Build UI         build_toolbar, build_file_browser, build_editor, build_terminal
├── CSS              Zed One Dark theme
├── Activate         main window assembly
└── Main             entry point, cleanup
```

## SSH Architecture

```
User clicks SSH → Dialog (host/port/user) → Connect
    │
    ├─ VTE spawns: ssh -M -o ControlPath=/tmp/ed-ssh-PID user@host
    │  (user authenticates here — password prompt in terminal)
    │
    ├─ poll_ssh_master_ready() checks for socket every 500ms
    │  └─ once socket exists → refresh_file_browser()
    │
    ├─ File browser: ssh_run("cd DIR && pwd && ls -1pA")
    │  (reuses ControlMaster — no re-auth)
    │
    ├─ Open file: ssh_run("cat '/path/to/file'")
    │
    └─ Save file: popen("ssh -o ControlPath=... cat > '/path'", "w")
```

All SSH commands multiplex over the single authenticated ControlMaster connection.

## Key Design Decisions

- **Single C file** — no splitting until complexity demands it
- **GtkTreeView** (not GtkListView) — simpler for hierarchical file trees
- **SSH via ControlMaster** — one auth, many channels; user sees password prompt in VTE
- **Lazy directory loading** — dummy child nodes expanded on demand
- **CSS theming** — all colors in one CSS provider, Zed One Dark palette
- **Font zoom via CSS** — dynamic GtkCssProvider swap on Ctrl+/-
