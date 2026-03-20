# Dependencies

Target platform: **Debian GNU/Linux 13 (trixie)**

## Build Dependencies (required)

| Package | Debian Trixie | Version | Purpose |
|---------|---------------|---------|---------|
| gcc | `gcc` | 14.2.0 | C compiler (gnu11) |
| make | `make` | 4.4.1 | Build system |
| pkg-config | `pkg-config` | 1.8.1 | Library flag resolution |
| GTK 4 | `libgtk-4-dev` | 4.18.6 | UI toolkit — windows, widgets, CSS theming |
| GtkSourceView 5 | `libgtksourceview-5-dev` | 5.16.0 | Syntax highlighting, line numbers, search, indenter, completion |
| VTE (GTK4) | `libvte-2.91-gtk4-dev` | 0.80.1 | Terminal emulator widget |

```bash
sudo apt install gcc make pkg-config libgtk-4-dev libgtksourceview-5-dev libvte-2.91-gtk4-dev
```

## Runtime Dependencies (optional)

Loaded at runtime via `dlopen()`. The application works without them — features gracefully degrade.

| Library | Debian Trixie | Version | Purpose | Fallback |
|---------|---------------|---------|---------|----------|
| WebKitGTK 6.0 | `libwebkitgtk-6.0-4` | 2.50.4 | Markdown preview rendering (HTML/CSS/JS) | Preview unavailable |
| libcmark | `libcmark0.30.2` | 0.30.2 | CommonMark markdown → HTML conversion | Built-in basic regex converter |

```bash
sudo apt install libwebkitgtk-6.0-4 libcmark0.30.2
```

### dlopen details

**libcmark:**
- Searched: `libcmark.so.0.30.2`, `libcmark.so`
- Symbol: `cmark_markdown_to_html`

**libwebkitgtk-6.0:**
- Searched: `libwebkitgtk-6.0.so.4`
- Symbols: `webkit_web_view_get_type`, `webkit_web_view_new`, `webkit_web_view_load_html`, `webkit_settings_new`, `webkit_settings_set_hardware_acceleration_policy`, `webkit_web_view_set_settings`

## System Tools

| Tool | Debian Trixie | Version | Purpose |
|------|---------------|---------|---------|
| `openssh-client` | `openssh-client` | 10.0p1 | SSH remote editing (ControlMaster multiplexing) |
| `grep` | `grep` | 3.11 | Global search (Ctrl+Shift+F) |
| `git` | `git` | 2.47.3 | File browser git status labels |
| `rm`, `stat` | `coreutils` | 9.7 | File deletion, SSH remote file change detection |

```bash
sudo apt install openssh-client grep git coreutils
```

> Note: `grep`, `git`, and `coreutils` are typically pre-installed on Debian. `openssh-client` is needed only for SSH remote editing.

## Linked Libraries

From `pkg-config` and Makefile `LDFLAGS`:

```
-lgtk-4 -lgtksourceview-5 -lvte-2.91-gtk4
-lpangocairo-1.0 -lpango-1.0 -lharfbuzz
-lgdk_pixbuf-2.0 -lcairo-gobject -lcairo
-lgraphene-1.0 -lgio-2.0 -lgobject-2.0 -lglib-2.0
-lvulkan -ldl
```

## CDN Dependencies (markdown preview)

Used inside the WebKitWebView for markdown preview rendering (requires internet connection):

| Library | Version | Purpose |
|---------|---------|---------|
| [KaTeX](https://katex.org/) | 0.16.9 | LaTeX math rendering (`$...$`, `$$...$$`, multiline `\begin{pmatrix}`) |
| [mermaid.js](https://mermaid.js.org/) | 10.x | Diagram rendering (` ```mermaid ` code blocks) |

## Platform

- **OS:** Debian GNU/Linux 13 (trixie)
- **Kernel:** 6.12.73+deb13
- **Display:** X11 or Wayland (GTK4 supports both)
- **C standard:** gnu11
- **Minimum GTK:** 4.14 (for `GtkFileChooserDialog`, `GtkFontDialogButton`, `gtk_css_provider_load_from_string`)

## Quick Install (all dependencies)

```bash
# Build dependencies
sudo apt install gcc make pkg-config libgtk-4-dev libgtksourceview-5-dev libvte-2.91-gtk4-dev

# Optional runtime (markdown preview)
sudo apt install libwebkitgtk-6.0-4 libcmark0.30.2

# System tools (usually pre-installed)
sudo apt install openssh-client git grep coreutils
```
