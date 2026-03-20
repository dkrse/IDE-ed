#ifndef ED_H
#define ED_H

#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>
#include <vte/vte.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <fcntl.h>

/* ── EdFileItem GObject ───────────────────────────────────────────── */

#define ED_TYPE_FILE_ITEM (ed_file_item_get_type())
G_DECLARE_FINAL_TYPE(EdFileItem, ed_file_item, ED, FILE_ITEM, GObject)

struct _EdFileItem {
    GObject parent_instance;
    char *icon;
    char *name;
    char *path;
    gboolean is_dir;
    gboolean loaded;
    GListStore *children; /* lazily created for directories */
};

EdFileItem *ed_file_item_new(const char *icon, const char *name,
                             const char *path, gboolean is_dir);

/* ── Types ─────────────────────────────────────────────────────────── */

typedef struct {
    char *filepath;       /* local path or remote path */
    GtkWidget *scrolled;
    GtkSourceView *view;
    GtkSourceBuffer *buffer;
    GtkWidget *label_box; /* box containing icon + label */
    GtkWidget *label;
    gboolean modified;
    GtkSourceSearchContext *search_ctx;
    GtkWidget *match_overlay;   /* GtkDrawingArea for scrollbar match marks */
    int *match_lines;           /* cached array of match line numbers */
    int match_lines_count;      /* number of entries in match_lines */
    GtkWidget *page_widget;     /* overlay wrapping scrolled, used as notebook page */
    GFileMonitor *file_monitor; /* local file change monitor */
    gint64 remote_mtime;        /* last known mtime for SSH files (epoch seconds) */

    /* mmap virtual viewer (huge files >50 MB, read-only) */
    char *mmap_data;            /* mmap'd file contents (NULL if not mmap mode) */
    gsize mmap_size;            /* size of mmap'd region */
    gsize *mmap_line_offsets;   /* byte offset of each line start */
    guint mmap_line_count;      /* total number of lines */
    guint mmap_visible_start;   /* first visible line currently loaded */
    guint mmap_visible_end;     /* last visible line currently loaded */
    gulong mmap_adj_handler;    /* signal handler for vadjustment changes */
    GtkWidget *mmap_info_bar;   /* info label showing line range */

} TabInfo;

/* ── Markdown preview tab ──────────────────────────────────────────── */

typedef struct {
    TabInfo *source_tab;        /* editor tab this preview belongs to */
    GtkWidget *md_webview;      /* WebKitWebView */
    GtkWidget *page_widget;     /* notebook page (box wrapping webview) */
    GtkWidget *label_box;       /* tab label */
    GtkWidget *label;
    guint md_debounce_id;       /* debounce timer */
    gulong buffer_handler;      /* "changed" signal handler id */
} MdPreviewTab;

typedef struct {
    GtkApplication *app;
    GtkWidget *window;

    /* layout */
    GtkWidget *outer_paned;
    GtkWidget *inner_paned;

    /* header bar area */
    GtkWidget *headerbar;

    /* file browser */
    GtkWidget *file_panel;      /* outer box with header */
    GtkWidget *file_scrolled;
    GtkWidget *file_tree;       /* GtkListView */
    GListStore *file_store;     /* root-level items */
    GtkTreeListModel *tree_model;
    GtkWidget *file_header_label;
    GtkWidget *file_context_menu;        /* right-click popover */
    EdFileItem *context_item;            /* item right-clicked (ref held) */
    char *context_parent_dir;            /* parent dir for "new" ops */
    int inotify_fd;                  /* inotify file descriptor */
    int inotify_wd;                  /* inotify watch descriptor */
    guint inotify_source_id;         /* GLib IO watch source */
    guint dir_debounce_id;           /* debounce timer */
    guint ssh_poll_id;               /* SSH file change polling timer */

    /* editor notebook */
    GtkWidget *notebook;
    GtkWidget *search_revealer;
    GtkWidget *search_entry;
    GtkWidget *search_count_label;
    GtkWidget *replace_entry;
    GtkWidget *replace_row;              /* box containing replace widgets */
    GtkWidget *editor_overlay;           /* GtkOverlay wrapping notebook */
    GtkSourceSearchSettings *search_settings;

    /* status bar */
    GtkWidget *statusbar;
    GtkWidget *lang_label;
    GtkWidget *pos_label;

    /* terminal */
    GtkWidget *term_box;        /* outer box with header */
    GtkWidget *term_notebook;
    GtkWidget *term_header_label;

    /* ssh state */
    gboolean ssh_connected;
    char *ssh_host;
    char *ssh_user;
    int   ssh_port;
    char *ssh_ctl_path;    /* ControlMaster socket path */
    char *ssh_askpass_path; /* temp askpass script */

    /* settings */
    char *editor_font;       /* e.g. "Monospace" */
    int   editor_font_size;  /* pt */
    char *browser_font;
    int   browser_font_size;
    char *terminal_font;
    int   terminal_font_size;
    gboolean show_line_numbers;
    int   line_number_font_size;
    double line_height;
    gboolean highlight_current_line;
    char *style_scheme;
    gboolean dark_mode;
    gboolean show_browser;      /* persisted panel visibility */
    gboolean show_terminal;

    /* tabs */
    GPtrArray *tabs;
    GHashTable *tab_map;     /* page_widget → TabInfo* for O(1) lookup */

    /* file browser settings */
    int debounce_ms;         /* inotify debounce interval (ms) */

    /* git */
    GHashTable *git_statuses; /* relative path → git status char (M/?/A/D) */
    char *git_root;           /* root of git repo (NULL if not a repo) */

    /* word completion */
    GtkSourceCompletionWords *word_provider;

    /* split view */
    GtkWidget *split_paned;         /* GtkPaned for split view (NULL if not split) */
    GtkSourceView *split_view;      /* secondary view (NULL if not split) */
    GtkWidget *split_scrolled;      /* scrolled window for split view */

    /* markdown preview tabs */
    GPtrArray *md_previews;         /* MdPreviewTab* array */

    /* global search */
    GtkWidget *global_search_revealer;
    GtkWidget *global_search_entry;
    GtkWidget *global_search_results;  /* GtkListBox */
    GtkWidget *global_search_scrolled;
} EdApp;

/* ── ssh.c ─────────────────────────────────────────────────────────── */

char       *ssh_build_cmd(EdApp *app, const char *remote_cmd);
char       *ssh_run(EdApp *app, const char *remote_cmd);
void        ssh_run_async(EdApp *app, const char *remote_cmd,
                          GAsyncReadyCallback callback, gpointer user_data);
char       *ssh_run_async_finish(GAsyncResult *result, GError **error);
GSubprocess *ssh_spawn_for_stdout(EdApp *app, const char *remote_cmd);
void        ssh_stop_master(EdApp *app);
void        show_ssh_dialog(EdApp *app);
void        spawn_ssh_session(EdApp *app);

/* ── indenter.c ────────────────────────────────────────────────────── */

#define ED_TYPE_INDENTER (ed_indenter_get_type())
G_DECLARE_FINAL_TYPE(EdIndenter, ed_indenter, ED, INDENTER, GObject)

EdIndenter *ed_indenter_new(void);

/* ── editor.c ──────────────────────────────────────────────────────── */

TabInfo    *get_tab(EdApp *app, int index);
TabInfo    *get_current_tab(EdApp *app);
TabInfo    *find_tab_by_widget(EdApp *app, GtkWidget *page_w);
void        update_tab_label(TabInfo *tab);
void        on_buffer_changed(GtkTextBuffer *buffer, gpointer data);
int         add_new_tab(EdApp *app, const char *filepath);
void        close_current_tab(EdApp *app);
void        open_file_in_tab(EdApp *app, const char *filepath);
void        open_huge_file_in_tab(EdApp *app, const char *filepath);
void        open_remote_file_in_tab(EdApp *app, const char *filepath);
void        save_current_tab(EdApp *app);
void        save_as_current_tab(EdApp *app);
void        close_tab_with_confirm(EdApp *app, TabInfo *tab);
void        close_tab_immediate(EdApp *app, TabInfo *tab);
void        apply_editor_settings(EdApp *app);
void        apply_style_scheme(EdApp *app);
void        update_statusbar(EdApp *app);
void        update_current_line_highlight(EdApp *app);
void        open_file_dialog(EdApp *app);
void        ensure_search_context(EdApp *app, TabInfo *tab);
void        reload_tab_if_changed(EdApp *app, TabInfo *tab);
void        setup_file_monitor(EdApp *app, TabInfo *tab);
void        start_ssh_file_polling(EdApp *app);
void        stop_ssh_file_polling(EdApp *app);
void        show_goto_line_dialog(EdApp *app);
void        show_search_bar(EdApp *app);
void        show_global_search(EdApp *app);
void        toggle_split_view(EdApp *app, GtkOrientation orientation);
void        close_split_view(EdApp *app);
void        on_global_search_activate(GtkEntry *entry, gpointer data);
void        on_global_result_clicked(GtkListBox *box, GtkListBoxRow *row,
                                      gpointer data);
void        show_replace_bar(EdApp *app);
void        hide_search_bar(EdApp *app);
void        search_next(EdApp *app);
void        search_prev(EdApp *app);
void        search_replace_one(EdApp *app);
void        search_replace_all(EdApp *app);

/* ── file_browser.c ────────────────────────────────────────────────── */

int         cmp_file_items(gconstpointer a, gconstpointer b, gpointer data);
void        populate_file_store(EdApp *app, const char *dirpath,
                                GListStore *store);
void        populate_file_store_remote(EdApp *app, const char *dirpath,
                                       GListStore *store);
void        refresh_file_browser(EdApp *app);
void        refresh_git_status(EdApp *app);
void        build_file_browser(EdApp *app);

/* ── terminal.c ────────────────────────────────────────────────────── */

VteTerminal *get_current_terminal(EdApp *app);
void        add_terminal_tab(EdApp *app);
void        spawn_local_shell_in(EdApp *app, VteTerminal *term);
void        build_terminal(EdApp *app);
void        apply_terminal_font(EdApp *app);

/* ── ui.c ──────────────────────────────────────────────────────────── */

void        load_css(gboolean dark);
void        reload_theme(EdApp *app);
GtkWidget  *make_panel_header(const char *title, GtkWidget **out_label);
void        build_toolbar(EdApp *app, GtkWidget *box);
void        build_editor(EdApp *app);
void        show_settings_dialog(EdApp *app);
void        apply_browser_font(EdApp *app);
void        apply_terminal_font(EdApp *app);

/* ── markdown.c ────────────────────────────────────────────────────── */

gboolean    md_preview_available(void);
gboolean    is_markdown_file(const char *filepath);
void        md_toggle_preview(EdApp *app, TabInfo *tab);
MdPreviewTab *md_find_preview_for_tab(EdApp *app, TabInfo *tab);
MdPreviewTab *md_get_current_preview(EdApp *app);
void        md_close_preview(EdApp *app, MdPreviewTab *preview);
void        md_zoom(MdPreviewTab *preview, double delta);

#endif /* ED_H */
