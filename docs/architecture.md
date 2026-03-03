# Architecture

## Overview

ed is a modular GTK4 IDE written in C, split across 6 source files with a shared header. It features three panels: file browser, tabbed text editor (GtkSourceView), and tabbed VTE terminal. It supports SSH remote editing with password-based authentication.

## Layout

```
┌─────────────────────────────────────────────────┐
│ Menu: [File] [Edit] [View] [SSH]                │
├──────────┬──────────────────────────────────────┤
│ File     │  GtkNotebook (tabbed editor)         │
│ Browser  │    GtkSourceView per tab             │
│          │    (line numbers, syntax-ready)       │
│ GtkList  ├──────────────────────────────────────┤
│ View     │  GtkNotebook (tabbed terminals)      │
│          │    VteTerminal per tab               │
└──────────┴──────────────────────────────────────┘
```

- **Outer GtkPaned** (horizontal) — file browser | right panel
- **Inner GtkPaned** (vertical) — editor notebook | terminal notebook

## Source Structure

```
src/
├── ed.h             Shared header (EdApp, TabInfo, EdFileItem, forward declarations)
├── ui.c             CSS (light theme), menubar, key bindings, settings dialog, activate, main
├── editor.c         Tab management, file I/O, GtkSourceView, font/line-number settings
├── file_browser.c   EdFileItem GObject, GtkTreeListModel, populate local/remote, apply_browser_font
├── terminal.c       Tabbed VTE terminals, spawn shell, child-exited handler, apply_terminal_font
└── ssh.c            SSH dialog (with password), ControlMaster, SSH_ASKPASS, spawn_ssh_session
```

## Menu Structure

- **File** — New File, Open File, Open Directory, Save, Close Tab
- **Edit** — Settings
- **View** — File Browser (toggle), Terminal (toggle)
- **SSH** — Connect, Disconnect

## SSH Architecture

```
User: Menu → SSH → Connect → Dialog (host/port/user/password) → Connect
    │
    ├─ create_askpass_script() writes temp /tmp/ed-askpass-PID
    │  (echoes the password from dialog)
    │
    ├─ ssh_establish_master(): setsid ssh -M -N with SSH_ASKPASS
    │  (background, no terminal needed — password via askpass script)
    │
    ├─ poll_ssh_master_then_connect() checks for socket every 300ms
    │  └─ once socket exists → cleanup askpass, refresh_file_browser, spawn_ssh_session
    │
    ├─ File browser: ssh_run("cd DIR && pwd && ls -1pA")
    │  (reuses ControlMaster — no re-auth)
    │
    ├─ Open file: ssh_run("cat '/path/to/file'")
    │
    ├─ Save file: popen("ssh -o ControlPath=... cat > '/path'", "w")
    │
    └─ Terminal: ssh via ControlPath (no password needed)
```

All SSH commands multiplex over the single authenticated ControlMaster connection.

## Key Design Decisions

- **Multi-file layout** — split by concern (ui, editor, file_browser, terminal, ssh)
- **GtkListView + GtkTreeListModel** — scalable tree for file browser with EdFileItem GObject
- **GtkSourceView** — line numbers, syntax highlighting ready
- **SSH via ControlMaster + SSH_ASKPASS** — password entered in dialog, no terminal interaction needed
- **Lazy directory loading** — children populated on first expand
- **CSS theming** — light theme, all colors in CSS providers
- **Font zoom via CSS** — dynamic GtkCssProvider swap on Ctrl+/-
- **Tabbed terminals** — multiple VTE terminals in a GtkNotebook
- **Settings dialog** — configurable fonts for editor, file browser, terminal, and line numbers
