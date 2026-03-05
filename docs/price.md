# Odhad ceny aplikácie — ed (GTK4 IDE)

## Zhrnutie

| Metrika | Hodnota |
|---------|---------|
| Zdrojový kód | ~6 810 riadkov C (+ 257 riadkov header) |
| Dokumentácia | ~1 500 riadkov (architecture, changelog, diagrams, README, CLAUDE.md, price.md) |
| Počet modulov | 8 (ui, editor, file_browser, terminal, ssh, indenter, markdown, header) |
| **Odhadovaná cena (freelance)** | **5 000 – 8 000 €** |
| **Odhadovaná cena (agentúra)** | **12 000 – 20 000 €** |

## Rozpis podľa modulov

### 1. Editor — editor.c (1 886 riadkov)
**Odhad: 1 000 – 1 800 €**

- Tabbed editor s GtkSourceView (syntax highlighting, line numbers, style schemes)
- File I/O (lokálne + SSH async čítanie/zápis, streamed 64KB chunks)
- Find & Replace s GtkSourceSearchContext (async forward/backward, match count)
- Scrollbar match marks (GtkDrawingArea + cairo, cached match positions)
- Save As (GtkFileChooserDialog), unsaved changes guard (per-tab + window-close)
- GFileMonitor (lokálne), SSH mtime polling (batched stat)
- Global search (grep across files, GTask background)
- Split view (GtkPaned, shared buffer)
- Word completion (GtkSourceCompletionWords)
- Mmap virtual viewer (>50 MB files)
- Markdown preview tab icon
- Undo/Redo (natívne GTK4)

**Prečo relatívne lacné:** GtkSourceView robí ťažkú prácu (highlighting, search context, undo). Väčšina kódu je "lepidlo" — prepojenie widgetov, signal handling, async callbacky. Žiadna vlastná implementácia editora, parsera, ani syntax engine.

### 2. File Browser — file_browser.c (1 604 riadkov)
**Odhad: 1 200 – 2 000 €**

- EdFileItem GObject s lazy loading
- GtkTreeListModel + GtkListView + factory bind/unbind
- Lokálne populate + inotify auto-refresh s debounce
- Remote populate (async SSH ls) + SSH directory load queue (max 4 concurrent)
- CRUD kontext menu (New File, New Folder, Rename, Delete) — lokálne aj SSH
- Drag & drop — interný move (GtkDragSource/DropTarget per row) + externý copy (GdkFileList)
- Targeted directory refresh (refresh_dir_by_path)
- No-overwrite politika pre externý drop
- Git status colors (async git status --porcelain)

**Prečo najdrahší modul:** GtkTreeListModel s lazy loading je komplexné API. DnD vyžaduje ref-counting, factory lifecycle management. CRUD cez SSH pridáva ďalšiu vrstvu. Inotify integrácia s debounce. Najväčší modul s najväčšou povrchovou plochou pre bugy.

### 3. UI — ui.c (1 654 riadkov)
**Odhad: 1 000 – 1 600 €**

- CSS theme (light + dark variants, všetky widgety)
- Menubar (File, Edit, View, SSH) s GAction
- Key bindings (Ctrl+S/O/W/T/F/H/G/Z/M/Tab/+/-/\, Escape)
- Settings dialog (3× font chooser, line numbers, line height, theme dropdown, panel visibility)
- Settings persistence (GKeyFile, ~/.config/ed/settings.ini, [view] section)
- Session/layout persistence (window size, paned positions in session.ini)
- Go-to-Line dialog
- SSH remote directory dialog
- Search bar UI (GtkRevealer, entry, count, nav buttons, replace row)
- Window close guard
- Status bar (cursor position + language)

**Prečo stredné:** Veľa boilerplate kódu (gtk_box_new, gtk_grid_attach, signal connects). Settings persistence je triviálna (GKeyFile). CSS je manuálne ale jednoduché.

### 4. SSH — ssh.c (714 riadkov)
**Odhad: 800 – 1 400 €**

- SSH dialog (host, port, user, password + saved bookmarks dropdown)
- ControlMaster s SSH_ASKPASS (askpass script via g_mkstemp) + ControlPersist
- Secure socket (g_mkdtemp)
- ssh_build_argv (priame argv, bez string parsing)
- ssh_run (sync), ssh_run_async (GSubprocess + GTask)
- Connection polling s feedback ("Connecting...") + exponential backoff (100ms→2s)
- Connection bookmarks (connections.ini, save/load/delete)
- spawn_ssh_session (VTE)

**Prečo relatívne drahé na počet riadkov:** SSH integrácia vyžaduje bezpečnostné znalosti (no system(), shell quoting, secure temp files, ControlMaster lifecycle). Async pattern s GTask. Debugovanie SSH problémov je časovo náročné.

### 5. Indenter — indenter.c (275 riadkov)
**Odhad: 200 – 400 €**

- GtkSourceIndenter interface implementácia
- Smart indent pre brace blocks a continuation lines

**Prečo lacné:** Malý, izolovaný modul. GtkSourceIndenter API je jednoduché.

### 6. Terminal — terminal.c (199 riadkov)
**Odhad: 150 – 300 €**

- Tabbed VTE terminals s add/close
- Spawn shell, child-exited handler
- Font aplikácia

**Prečo najlacnejší:** VTE robí všetku prácu. Minimum vlastného kódu.

### 7. Markdown — markdown.c (478 riadkov)
**Odhad: 400 – 700 €**

- dlopen/dlsym pre WebKitGTK 6.0 a libcmark (voliteľné runtime závislosti)
- basic_md_to_html() fallback konvertor (regex-based)
- convert_mermaid_blocks() pre mermaid.js podporu
- HTML šablóny (light/dark) s KaTeX auto-render + mermaid.js CDN
- GtkPaned split (editor | preview), 500ms debounce
- HW acceleration disabled (WEBKIT_DISABLE_DMABUF_RENDERER)

**Prečo stredné:** dlopen/dlsym pattern je netriviálny. HTML šablóny s CDN integráciou. GPU compatibility workarounds.

### 8. Architektúra a dokumentácia
**Odhad: 300 – 500 €**

- ed.h shared header s typmi a deklaráciami
- Makefile
- architecture.md, changelog.md, diagrams.md (mermaid), README.md, CLAUDE.md, price.md

## Kritické zhodnotenie — prečo NIE je to drahšie

### Čo aplikácia NEMÁ (a produkčné IDE áno):

| Chýbajúca funkcia | Dopad na cenu keby existovala |
|---|---|
| Autocompletion / LSP | +5 000 – 15 000 € (najkomplexnejšia feature IDE) |
| Git integrácia (full: commit, diff, blame, branches) | +2 000 – 5 000 € |
| Multi-cursor editing | +1 000 – 3 000 € |
| Plugin/extension systém | +3 000 – 8 000 € |
| Project management (workspace, build configs) | +2 000 – 4 000 € |
| Debugging (DAP) | +3 000 – 8 000 € |
| Lokalizácia (i18n) | +500 – 1 000 € |
| Testy (unit, integration) | +1 500 – 3 000 € |
| CI/CD pipeline | +500 – 1 000 € |
| Cross-platform build (Windows, macOS) | +2 000 – 5 000 € |
| Accessibility (a11y) | +1 000 – 2 000 € |
| Automated error reporting | +500 – 1 000 € |

### Čo znižuje reálnu hodnotu:

1. **Silná závislosť na knižniciach** — GtkSourceView robí syntax highlighting, search, undo/redo. VTE robí terminál. GTK robí UI. Vlastný kód je hlavne "lepidlo".

2. **Žiadne testy** — žiadny unit test, integration test, ani CI. V produkcii je to riziko. Pridanie testov by stálo 20-30% z ceny kódu.

3. **Jeden cieľový OS** — len Linux s GTK4. Žiadna portabilita.

4. **Chýba error handling na mnohých miestach** — SSH zlyhania sú logované cez g_warning ale používateľ často nedostane vizuálny feedback.

5. **Jednoduchý settings systém** — žiadne profily, žiadny import/export, žiadna per-project konfigurácia.

6. **SSH len s heslom** — žiadna podpora pre SSH kľúče s passphrase, agent forwarding, jump hosts, ProxyCommand.

### Čo zvyšuje hodnotu:

1. **Bezpečnosť** — konzistentný prístup (no system(), argv-based spawning, g_shell_quote, mkstemp/mkdtemp). To je nad priemer pre hobby projekt.

2. **Async všade** — SSH operácie neblokujú UI (file listing, file read, mtime polling). To je ťažšie než synchronný kód.

3. **Fungujúci SSH workflow** — browse + edit + save + terminal cez jeden ControlMaster. To je netriviálna integrácia.

4. **Čistá architektúra** — moduly sú dobre oddelené, shared state cez EdApp struct, konzistentné konvencie.

## Porovnanie s alternatívami

| Editor | Riadky kódu | Tím | Vývoj |
|--------|-------------|-----|-------|
| **ed (tento)** | ~6 810 C | 1 človek + AI | ~3 dni |
| **Mousepad** (Xfce editor) | ~15 000 C | komunita | roky |
| **Gedit** | ~40 000 C | GNOME tím | 20 rokov |
| **VS Code** | ~1M TypeScript | Microsoft, 100+ ľudí | 10+ rokov |
| **Sublime Text** | neznáme (C++) | malý tím | 10+ rokov |

ed je porovnateľný s jednoduchým textovým editorom (Mousepad úroveň), nie s IDE (VS Code, Sublime).

## Výkon a odozva — porovnanie s konkurenciou

### Prečo je C/GTK4 rýchlejší

ed je natívna C aplikácia kompilovaná do strojového kódu. Žiadny runtime, žiadny garbage collector, žiadny JIT. To má merateľný dopad:

| Metrika | ed (C/GTK4) | VS Code (Electron) | Zed (Rust/GPU) | Sublime Text (C++) |
|---------|-------------|---------------------|-----------------|---------------------|
| **Studený štart** | ~100–200 ms | ~2 000–4 000 ms | ~300–600 ms | ~400–800 ms |
| **RAM (prázdny)** | ~30–50 MB | ~300–500 MB | ~80–150 MB | ~80–120 MB |
| **RAM (10 tabov)** | ~50–80 MB | ~500–800 MB | ~150–250 MB | ~120–200 MB |
| **Input latency** | ~5–10 ms | ~30–80 ms | ~5–10 ms | ~10–20 ms |
| **Žiadne preblikávanie** | áno (natívne GTK) | nie (Chromium repaint) | áno (GPU rendered) | áno (custom renderer) |
| **GC pauzy** | žiadne | áno (V8 GC, 5–50 ms) | žiadne | žiadne |

*Hodnoty sú orientačné odhady na typickom Linux stroji, nie benchmarky.*

### Kde ed vyhráva

**1. Studený štart (~100-200 ms)**

ed nemá čo načítavať — žiadne extensions, žiadny Node.js runtime, žiadny Electron. Spustí sa GTK application loop a renderuje prvý frame. VS Code musí naštartovať Chromium + Node.js + extension host, čo trvá 2-4 sekundy aj na rýchlom SSD.

**2. Pamäťová náročnosť (~30-50 MB)**

Electron (VS Code) potrebuje celý Chromium renderer process. Každý tab vo VS Code je v podstate webová stránka. ed alokuje len GtkSourceBuffer (textový buffer) + widgety. Na stroji s 4 GB RAM je to zásadný rozdiel.

**3. Input latency (~5-10 ms)**

Keystroke v ed ide: `X11/Wayland event → GTK event controller → GtkSourceBuffer insert → cairo redraw`. V VS Code: `Chromium input → IPC → Monaco editor JS → DOM mutation → Chromium layout → Chromium paint → Chromium composite`. Viac vrstiev = viac latencie. Pri rýchlom písaní (>100 WPM) je rozdiel citeľný.

**4. Žiadne preblikávanie (flicker)**

GTK4 používa natívny rendering pipeline s double-buffering. Žiadny DOM reflow, žiadny CSS recalc, žiadny Chromium compositor. Scroll, resize, tab prepínanie — všetko je okamžité bez vizuálnych artefaktov. VS Code má notoricky známe problémy s flickerom pri rýchlom scrolle, prepínaní tabov, a otváraní panelos.

**5. Žiadne GC pauzy**

V8 garbage collector vo VS Code občas zastaví JS execution na 5–50 ms. Pri veľkých súboroch alebo mnohých otvorených taboch sa to prejaví ako micro-stuttering. ed nemá GC — pamäť sa uvoľňuje deterministicky cez `g_free()` / `g_object_unref()`.

### Kde ed prehráva

**1. Veľké súbory (>1 MB)**

GtkSourceView nie je optimalizovaný na extrémne veľké súbory. Syntax highlighting a line counting sú O(n). Zed (tree-sitter + rope data structure + GPU rendering) a Sublime Text (custom engine) zvládajú 100 MB súbory plynulo. ed nad 10 MB vypína highlighting a nad 50 MB odmietne otvoriť.

**2. Rendering pipeline**

Zed renderuje text cez GPU (wgpu/Metal/Vulkan) — text je prakticky vždy 60 FPS aj pri rýchlom scrolle. GTK4 používa cairo (CPU) alebo Vulkan renderer (GTK 4.14+), čo je pomalšie než Zed-ov custom GPU pipeline. Sublime Text má tiež vlastný renderer optimalizovaný na text.

**3. Scroll performance pri mnohých match marks**

ed vykresľuje match marks cez cairo na GtkDrawingArea. Aj s cached line positions, cairo fill je pomalší než GPU instanced rendering (Zed). Pri 10 000+ matchoch v dlhom súbore môže byť rozdiel viditeľný.

**4. Syntax highlighting kvalita**

GtkSourceView používa regex-based highlighting (GtkSourceLanguage XML definície). Zed a VS Code (cez extension) používajú tree-sitter alebo TextMate grammars, čo je presnejšie a zvláda vložené jazyky (HTML + CSS + JS) lepšie.

### Realistické zhodnotenie

| Aspekt | Verdikt |
|--------|---------|
| Rýchlosť štartu | ed je **5-20× rýchlejší** než VS Code |
| Pamäť | ed používa **6-10× menej** RAM než VS Code |
| Input latency | ed je **porovnateľný** so Zed, **3-8× lepší** než VS Code |
| Flicker | ed **nemá** flicker, VS Code **má** |
| Veľké súbory | ed je **horší** než Zed a Sublime, **porovnateľný** s VS Code |
| Rendering | ed je **horší** než Zed (GPU), **porovnateľný** s Gedit/Mousepad |

**Záver k výkonu:** Áno, C/GTK4 dáva ed reálnu výhodu v štarte, pamäti a input latencii oproti Electron-based editorom. Oproti Zed (Rust/GPU) je ed porovnateľný v latencii ale horší v rendering pipeline. Oproti Sublime Text (C++) je ed porovnateľný v pamäti ale horší vo veľkých súboroch. Najväčšia výhoda ed je, že sa spustí okamžite a nežerie stovky MB RAM — čo je na slabších strojoch a remote SSH scenároch zásadné.

## Záver

**Realistická trhová hodnota: 5 000 – 8 000 €** (freelance sadzba 40-60 €/hod, ~120-170 hodín práce).

Keby to robil senior C/GTK developer od nuly bez AI, odhadujem 4-5 týždňov full-time práce. S AI asistenciou to vzniklo za ~3 dni, čo dramaticky znížilo reálne náklady, ale trhová hodnota sa odvíja od výsledku, nie od času.

Aplikácia je funkčný, dobre štrukturovaný editor s SSH podporou, markdown preview, git status, a layout persistence. Nie je to IDE v pravom zmysle slova — chýba autocompletion, debugging, plná git integrácia, projekt management. Je to "remote-capable text editor with terminal", nie konkurent VS Code.
