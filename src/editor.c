#include "ed.h"
#include <errno.h>

#define FILE_SIZE_WARN  (10 * 1024 * 1024)   /* 10 MB — incremental highlighting */
#define FILE_SIZE_HUGE  (50 * 1024 * 1024)   /* 50 MB — mmap virtual viewer */
#define FILE_SIZE_MAX  (2048LL * 1024 * 1024) /* 2 GB — absolute max for mmap */
#define STREAM_CHUNK_SIZE (64 * 1024)        /* 64 KB chunks for streamed reads */
#define MMAP_WINDOW_LINES 500                /* lines loaded around viewport */

static void draw_match_marks(GtkDrawingArea *area, cairo_t *cr,
                              int width, int height, gpointer data);
static void on_occurrences_changed(GtkSourceSearchContext *ctx,
                                    GParamSpec *pspec, gpointer data);
static void on_local_file_read_finish(GObject *source, GAsyncResult *result,
                                       gpointer data);
typedef struct {
    EdApp *app;
    GtkWidget *page_widget;
    char *filepath;
    gboolean large_file;
} AsyncRemoteCtx;
static void start_streamed_remote_read(AsyncRemoteCtx *ctx);
static void mmap_cleanup(TabInfo *tab);
/* ── Helpers ───────────────────────────────────────────────────────── */

TabInfo *get_tab(EdApp *app, int index)
{
    if (index < 0 || (guint)index >= app->tabs->len)
        return NULL;
    return g_ptr_array_index(app->tabs, index);
}

TabInfo *find_tab_by_widget(EdApp *app, GtkWidget *page_w)
{
    if (!page_w) return NULL;
    return g_hash_table_lookup(app->tab_map, page_w);
}

TabInfo *get_current_tab(EdApp *app)
{
    int page = gtk_notebook_get_current_page(GTK_NOTEBOOK(app->notebook));
    if (page < 0) return NULL;
    GtkWidget *page_w = gtk_notebook_get_nth_page(GTK_NOTEBOOK(app->notebook), page);
    return find_tab_by_widget(app, page_w);
}

void update_tab_label(TabInfo *tab)
{
    char *name = tab->filepath
        ? g_path_get_basename(tab->filepath)
        : g_strdup("untitled");
    char buf[256];
    snprintf(buf, sizeof(buf), "%s%s", tab->modified ? "● " : "", name);
    gtk_label_set_text(GTK_LABEL(tab->label), buf);
    g_free(name);
}

void on_buffer_changed(GtkTextBuffer *buffer G_GNUC_UNUSED, gpointer data)
{
    TabInfo *tab = data;
    if (!tab->modified) {
        tab->modified = TRUE;
        update_tab_label(tab);
    }
}

/* ── Current-line highlight via derived style scheme ───────────────── */

void update_current_line_highlight(EdApp *app)
{
    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app->tabs, i);
        gtk_source_view_set_highlight_current_line(t->view,
            app->highlight_current_line);
    }
}

/* ── Tab management ────────────────────────────────────────────────── */

/* ── Close tab (unconditional) ──────────────────────────────────────── */

void close_tab_immediate(EdApp *app, TabInfo *tab)
{
    /* close any associated markdown preview tab first */
    MdPreviewTab *mdp = md_find_preview_for_tab(app, tab);
    if (mdp) md_close_preview(app, mdp);

    int page = gtk_notebook_page_num(GTK_NOTEBOOK(app->notebook), tab->page_widget);
    if (page < 0) return;

    /* cleanup resources while tab is still valid */
    if (app->word_provider && tab->buffer)
        gtk_source_completion_words_unregister(app->word_provider,
            GTK_TEXT_BUFFER(tab->buffer));
    mmap_cleanup(tab);
    g_clear_object(&tab->search_ctx);
    g_free(tab->match_lines);
    tab->match_lines = NULL;
    if (tab->file_monitor) {
        g_file_monitor_cancel(tab->file_monitor);
        g_clear_object(&tab->file_monitor);
    }

    /* remove from array and hash map FIRST to prevent stale access from switch-page signal */
    g_hash_table_remove(app->tab_map, tab->page_widget);
    g_ptr_array_remove(app->tabs, tab);

    /* remove notebook page (may trigger switch-page, but tab is already gone from array) */
    gtk_notebook_remove_page(GTK_NOTEBOOK(app->notebook), page);

    /* now safe to free */
    g_free(tab->filepath);
    g_free(tab);

    if (app->tabs->len == 0)
        add_new_tab(app, NULL);
}

/* ── Unsaved changes dialog ────────────────────────────────────────── */

static void on_close_confirm_response(GObject *source, GAsyncResult *result,
                                       gpointer data)
{
    GtkAlertDialog *dlg = GTK_ALERT_DIALOG(source);
    EdApp *app = g_object_get_data(G_OBJECT(dlg), "ed-app");
    TabInfo *tab = data;

    int choice = gtk_alert_dialog_choose_finish(dlg, result, NULL);
    /* 0=Save, 1=Discard, 2=Cancel (or -1 on dismiss) */
    if (choice == 0) {
        /* switch to this tab for save */
        int pg = gtk_notebook_page_num(GTK_NOTEBOOK(app->notebook), tab->page_widget);
        if (pg >= 0) gtk_notebook_set_current_page(GTK_NOTEBOOK(app->notebook), pg);
        if (!tab->filepath) {
            save_as_current_tab(app);
            /* note: if user cancels Save As, tab remains open */
        } else {
            save_current_tab(app);
            close_tab_immediate(app, tab);
        }
    } else if (choice == 1) {
        close_tab_immediate(app, tab);
    }
    /* choice == 2 or -1: do nothing (cancel) */
}

void close_tab_with_confirm(EdApp *app, TabInfo *tab)
{
    if (!tab->modified) {
        close_tab_immediate(app, tab);
        return;
    }

    char *name = tab->filepath
        ? g_path_get_basename(tab->filepath)
        : g_strdup("untitled");
    char *msg = g_strdup_printf("Save changes to \"%s\"?", name);
    g_free(name);

    GtkAlertDialog *dlg = gtk_alert_dialog_new("%s", msg);
    g_free(msg);
    gtk_alert_dialog_set_detail(dlg,
        "Your changes will be lost if you don't save them.");
    const char *buttons[] = { "Save", "Discard", "Cancel", NULL };
    gtk_alert_dialog_set_buttons(dlg, buttons);
    gtk_alert_dialog_set_cancel_button(dlg, 2);
    gtk_alert_dialog_set_default_button(dlg, 0);

    g_object_set_data(G_OBJECT(dlg), "ed-app", app);
    gtk_alert_dialog_choose(dlg, GTK_WINDOW(app->window), NULL,
                             on_close_confirm_response, tab);
    g_object_unref(dlg);
}

static void on_tab_close_clicked(GtkButton *btn, gpointer data G_GNUC_UNUSED)
{
    EdApp *app = g_object_get_data(G_OBJECT(btn), "ed-app");
    GtkWidget *page_w = g_object_get_data(G_OBJECT(btn), "ed-page");

    TabInfo *tab = find_tab_by_widget(app, page_w);
    if (!tab) return;

    close_tab_with_confirm(app, tab);
}

/* ── Tab context menu ─────────────────────────────────────────────── */

typedef struct {
    EdApp *app;
    int mode;               /* 0=close, 1=others, 2=all, 3=right, 4=left */
    GtkWidget *ctx_page;    /* page_widget of right-clicked tab */
} TabCtxReq;

static gboolean tab_ctx_idle(gpointer data)
{
    TabCtxReq *r = data;
    EdApp *app = r->app;
    TabInfo *ctx_tab = find_tab_by_widget(app, r->ctx_page);

    if (r->mode == 0) {
        if (ctx_tab) close_tab_with_confirm(app, ctx_tab);
    } else {
        /* collect page_widgets to close (stable pointers even after removals) */
        GPtrArray *pages = g_ptr_array_new();
        int cp = ctx_tab
            ? gtk_notebook_page_num(GTK_NOTEBOOK(app->notebook), ctx_tab->page_widget)
            : -1;
        for (guint i = 0; i < app->tabs->len; i++) {
            TabInfo *t = app->tabs->pdata[i];
            int p = gtk_notebook_page_num(GTK_NOTEBOOK(app->notebook), t->page_widget);
            gboolean yes = FALSE;
            switch (r->mode) {
            case 1: yes = (t != ctx_tab); break;
            case 2: yes = TRUE; break;
            case 3: yes = (cp >= 0 && p > cp); break;
            case 4: yes = (cp >= 0 && p < cp); break;
            }
            if (yes) g_ptr_array_add(pages, t->page_widget);
        }
        for (guint i = 0; i < pages->len; i++) {
            TabInfo *t = find_tab_by_widget(app, pages->pdata[i]);
            if (t) close_tab_with_confirm(app, t);
        }
        g_ptr_array_free(pages, TRUE);
    }

    g_free(r);
    return G_SOURCE_REMOVE;
}

static void on_ctx_item_clicked(GtkButton *btn, gpointer data)
{
    GtkPopover *popover = GTK_POPOVER(data);

    TabCtxReq *r = g_new(TabCtxReq, 1);
    r->app      = g_object_get_data(G_OBJECT(popover), "ed-app");
    r->mode     = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(btn), "mode"));
    r->ctx_page = g_object_get_data(G_OBJECT(popover), "ctx-page");

    gtk_popover_popdown(popover);
    g_idle_add(tab_ctx_idle, r);
}

static void on_tab_right_click(GtkGestureClick *gesture G_GNUC_UNUSED,
                                int n_press G_GNUC_UNUSED,
                                double x G_GNUC_UNUSED, double y G_GNUC_UNUSED,
                                gpointer data)
{
    EdApp *app = data;
    GtkWidget *label_box = gtk_event_controller_get_widget(
        GTK_EVENT_CONTROLLER(gesture));

    TabInfo *tab = NULL;
    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = app->tabs->pdata[i];
        if (t->label_box == label_box) { tab = t; break; }
    }
    if (!tab) return;

    GtkWidget *popover = gtk_popover_new();
    g_object_set_data(G_OBJECT(popover), "ed-app", app);
    g_object_set_data(G_OBJECT(popover), "ctx-page", tab->page_widget);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_popover_set_child(GTK_POPOVER(popover), box);

    const char *labels[] = {
        "Close", "Close Others", "Close All",
        "Close to the Right", "Close to the Left"
    };
    for (int i = 0; i < 5; i++) {
        GtkWidget *btn = gtk_button_new_with_label(labels[i]);
        gtk_widget_add_css_class(btn, "flat");
        gtk_widget_set_sensitive(btn, TRUE);
        gtk_widget_set_can_target(btn, TRUE);
        g_object_set_data(G_OBJECT(btn), "mode", GINT_TO_POINTER(i));
        g_signal_connect(btn, "clicked",
                         G_CALLBACK(on_ctx_item_clicked), popover);
        gtk_box_append(GTK_BOX(box), btn);
    }
    gtk_widget_set_can_target(box, TRUE);
    gtk_widget_set_can_target(popover, TRUE);

    /* translate click coords from label_box to window space */
    double wx = 0, wy = 0;
    gtk_widget_translate_coordinates(label_box, app->window, x, y, &wx, &wy);

    gtk_widget_set_parent(popover, app->window);
    GdkRectangle rect = { (int)wx, (int)wy, 1, 1 };
    gtk_popover_set_pointing_to(GTK_POPOVER(popover), &rect);
    gtk_popover_set_has_arrow(GTK_POPOVER(popover), FALSE);
    gtk_popover_popup(GTK_POPOVER(popover));

    g_signal_connect_swapped(popover, "closed",
        G_CALLBACK(gtk_widget_unparent), popover);
}

static void on_md_preview_btn_clicked(GtkButton *btn, gpointer data)
{
    EdApp *app = data;
    GtkWidget *page_w = g_object_get_data(G_OBJECT(btn), "ed-page");
    TabInfo *tab = find_tab_by_widget(app, page_w);
    if (tab)
        md_toggle_preview(app, tab);
}

int add_new_tab(EdApp *app, const char *filepath)
{
    TabInfo *tab = g_new0(TabInfo, 1);
    tab->filepath = filepath ? g_strdup(filepath) : NULL;
    tab->modified = FALSE;

    tab->scrolled = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(tab->scrolled),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(tab->scrolled, TRUE);
    gtk_widget_set_hexpand(tab->scrolled, TRUE);

    tab->buffer = gtk_source_buffer_new(NULL);

    /* apply current style scheme */
    GtkSourceStyleSchemeManager *sm = gtk_source_style_scheme_manager_get_default();
    GtkSourceStyleScheme *scheme = gtk_source_style_scheme_manager_get_scheme(sm, app->style_scheme);
    if (scheme)
        gtk_source_buffer_set_style_scheme(tab->buffer, scheme);

    tab->view = GTK_SOURCE_VIEW(gtk_source_view_new_with_buffer(tab->buffer));
    gtk_source_view_set_show_line_numbers(tab->view, app->show_line_numbers);
    gtk_source_view_set_highlight_current_line(tab->view, app->highlight_current_line);
    gtk_source_view_set_insert_spaces_instead_of_tabs(tab->view, TRUE);
    gtk_source_view_set_tab_width(tab->view, 4);
    gtk_source_view_set_smart_backspace(tab->view, TRUE);
    gtk_source_view_set_indenter(tab->view,
        GTK_SOURCE_INDENTER(ed_indenter_new()));
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(tab->view), TRUE);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(tab->view), 8);
    gtk_text_view_set_right_margin(GTK_TEXT_VIEW(tab->view), 8);
    gtk_text_view_set_top_margin(GTK_TEXT_VIEW(tab->view), 6);
    gtk_text_view_set_bottom_margin(GTK_TEXT_VIEW(tab->view), 6);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(tab->view), GTK_WRAP_NONE);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(tab->scrolled),
                                  GTK_WIDGET(tab->view));

    /* wrap scrolled in overlay for match marks */
    tab->page_widget = gtk_overlay_new();
    gtk_overlay_set_child(GTK_OVERLAY(tab->page_widget), tab->scrolled);

    tab->match_overlay = gtk_drawing_area_new();
    gtk_widget_set_halign(tab->match_overlay, GTK_ALIGN_END);
    gtk_widget_set_size_request(tab->match_overlay, 8, -1);
    gtk_widget_set_can_target(tab->match_overlay, FALSE);
    gtk_widget_set_visible(tab->match_overlay, FALSE);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(tab->match_overlay),
                                    draw_match_marks, tab, NULL);
    gtk_overlay_add_overlay(GTK_OVERLAY(tab->page_widget), tab->match_overlay);

    /* tab label with close button */
    char *basename = filepath ? g_path_get_basename(filepath) : g_strdup("untitled");
    tab->label_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    tab->label = gtk_label_new(basename);
    g_free(basename);
    gtk_widget_add_css_class(tab->label, "tab-label");
    gtk_box_append(GTK_BOX(tab->label_box), tab->label);

    /* markdown preview toggle button for .md files */
    if (md_preview_available() && is_markdown_file(filepath)) {
        GtkWidget *md_btn = gtk_button_new_from_icon_name("view-reveal-symbolic");
        gtk_widget_add_css_class(md_btn, "flat");
        gtk_widget_add_css_class(md_btn, "tab-close-btn");
        gtk_widget_set_tooltip_text(md_btn, "Toggle Markdown Preview (Ctrl+M)");
        g_object_set_data(G_OBJECT(md_btn), "ed-page", tab->page_widget);
        g_signal_connect(md_btn, "clicked",
                         G_CALLBACK(on_md_preview_btn_clicked), app);
        gtk_box_append(GTK_BOX(tab->label_box), md_btn);
    }

    GtkWidget *close_btn = gtk_button_new_from_icon_name("window-close-symbolic");
    gtk_widget_add_css_class(close_btn, "flat");
    gtk_widget_add_css_class(close_btn, "tab-close-btn");
    gtk_box_append(GTK_BOX(tab->label_box), close_btn);

    /* right-click context menu on tab label */
    GtkGesture *rc = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(rc), 3);
    g_signal_connect(rc, "pressed", G_CALLBACK(on_tab_right_click), app);
    gtk_widget_add_controller(tab->label_box, GTK_EVENT_CONTROLLER(rc));

    g_ptr_array_add(app->tabs, tab);
    g_hash_table_insert(app->tab_map, tab->page_widget, tab);
    int index = app->tabs->len - 1;

    g_signal_connect(tab->buffer, "changed",
                     G_CALLBACK(on_buffer_changed), tab);
    g_signal_connect_swapped(tab->buffer, "notify::cursor-position",
                              G_CALLBACK(update_statusbar), app);

    g_object_set_data(G_OBJECT(close_btn), "ed-app", app);
    g_object_set_data(G_OBJECT(close_btn), "ed-page", tab->page_widget);
    g_signal_connect(close_btn, "clicked", G_CALLBACK(on_tab_close_clicked), NULL);

    /* enable word completion */
    GtkSourceCompletion *completion = gtk_source_view_get_completion(tab->view);
    if (!app->word_provider) {
        app->word_provider = gtk_source_completion_words_new("Words");
        g_object_set(app->word_provider,
                     "minimum-word-size", (guint)3, NULL);
    }
    gtk_source_completion_words_register(app->word_provider,
        GTK_TEXT_BUFFER(tab->buffer));
    gtk_source_completion_add_provider(completion,
        GTK_SOURCE_COMPLETION_PROVIDER(app->word_provider));

    /* insert after current tab, not at the end */
    int current = gtk_notebook_get_current_page(GTK_NOTEBOOK(app->notebook));
    int pos = (current >= 0) ? current + 1 : -1;
    int page = gtk_notebook_insert_page(GTK_NOTEBOOK(app->notebook),
                                         tab->page_widget, tab->label_box, pos);
    gtk_notebook_set_tab_reorderable(GTK_NOTEBOOK(app->notebook),
                                     tab->page_widget, TRUE);
    gtk_notebook_set_current_page(GTK_NOTEBOOK(app->notebook), page);
    return index; /* GPtrArray index, not notebook page index */
}

void close_current_tab(EdApp *app)
{
    TabInfo *tab = get_current_tab(app);
    if (!tab) return;
    close_tab_with_confirm(app, tab);
}

/* ── Async file load completion ────────────────────────────────────── */

typedef struct {
    EdApp *app;
    GtkWidget *page_widget; /* to find tab by widget if index shifts */
    gboolean large_file;    /* skip syntax highlighting */
    gint64 total_size;      /* file size for progress display, -1 if unknown */
} AsyncLoadCtx;

static void finish_load_into_tab(EdApp *app, GtkWidget *page_w,
                                 char *contents, gsize len,
                                 gboolean large_file)
{
    TabInfo *tab = find_tab_by_widget(app, page_w);
    if (!tab) { g_free(contents); return; }

    if (!g_utf8_validate(contents, len, NULL)) {
        char *valid = g_utf8_make_valid(contents, len);
        g_free(contents);
        contents = valid;
        len = strlen(contents);
    }

    /* block changed signal during load */
    g_signal_handlers_block_by_func(tab->buffer, on_buffer_changed, tab);

    if (tab->filepath) {
        GtkSourceLanguageManager *lm = gtk_source_language_manager_get_default();
        GtkSourceLanguage *lang = gtk_source_language_manager_guess_language(lm, tab->filepath, NULL);
        if (large_file) {
            /* for large files: disable highlighting BEFORE text insertion,
               set language AFTER — this lets GtkSourceView scan lazily
               (only visible region + margins) instead of full-buffer scan */
            gtk_source_buffer_set_highlight_syntax(tab->buffer, FALSE);
            gtk_source_buffer_set_language(tab->buffer, NULL);
        } else {
            gtk_source_buffer_set_language(tab->buffer, lang);
            gtk_source_buffer_set_highlight_syntax(tab->buffer, lang != NULL);
        }
    }

    gtk_text_buffer_set_text(GTK_TEXT_BUFFER(tab->buffer), contents, (int)len);

    /* for large files: enable highlighting AFTER text insertion so the engine
       only processes visible regions incrementally, not the entire buffer */
    if (large_file && tab->filepath) {
        GtkSourceLanguageManager *lm = gtk_source_language_manager_get_default();
        GtkSourceLanguage *lang = gtk_source_language_manager_guess_language(lm, tab->filepath, NULL);
        if (lang) {
            gtk_source_buffer_set_language(tab->buffer, lang);
            gtk_source_buffer_set_highlight_syntax(tab->buffer, TRUE);
        }
    }
    tab->modified = FALSE;
    update_tab_label(tab);

    g_signal_handlers_unblock_by_func(tab->buffer, on_buffer_changed, tab);
    g_free(contents);

    /* set up file monitor for local files */
    if (!app->ssh_connected && tab->filepath)
        setup_file_monitor(app, tab);

    update_statusbar(app);
}

/* ── File monitoring (auto-reload on external change) ──────────────── */

static void on_file_changed(GFileMonitor *monitor G_GNUC_UNUSED,
                             GFile *file G_GNUC_UNUSED,
                             GFile *other G_GNUC_UNUSED,
                             GFileMonitorEvent event, gpointer data)
{
    TabInfo *tab = data;
    if (event != G_FILE_MONITOR_EVENT_CHANGED &&
        event != G_FILE_MONITOR_EVENT_CREATED)
        return;
    if (tab->modified) return; /* don't overwrite unsaved changes */

    /* find the app from tab — walk up widget hierarchy to get window */
    GtkWidget *win = GTK_WIDGET(gtk_widget_get_root(tab->page_widget));
    EdApp *app = g_object_get_data(G_OBJECT(win), "ed-app");
    if (!app) return;

    /* reload the file */
    GFile *gfile = g_file_new_for_path(tab->filepath);
    AsyncLoadCtx *ctx = g_new0(AsyncLoadCtx, 1);
    ctx->app = app;
    ctx->page_widget = tab->page_widget;
    ctx->large_file = FALSE;
    g_file_load_contents_async(gfile, NULL, on_local_file_read_finish, ctx);
    g_object_unref(gfile);
}

void setup_file_monitor(EdApp *app G_GNUC_UNUSED, TabInfo *tab)
{
    if (tab->file_monitor) {
        g_file_monitor_cancel(tab->file_monitor);
        g_clear_object(&tab->file_monitor);
    }
    if (!tab->filepath) return;

    GFile *gfile = g_file_new_for_path(tab->filepath);
    tab->file_monitor = g_file_monitor_file(gfile, G_FILE_MONITOR_NONE,
                                             NULL, NULL);
    g_object_unref(gfile);
    if (tab->file_monitor)
        g_signal_connect(tab->file_monitor, "changed",
                         G_CALLBACK(on_file_changed), tab);
}

void reload_tab_if_changed(EdApp *app, TabInfo *tab)
{
    if (!tab || !tab->filepath || tab->modified) return;

    if (app->ssh_connected) {
        AsyncRemoteCtx *ctx = g_new0(AsyncRemoteCtx, 1);
        ctx->app = app;
        ctx->page_widget = tab->page_widget;
        ctx->filepath = g_strdup(tab->filepath);
        start_streamed_remote_read(ctx);
    }
    /* local files are handled by GFileMonitor — no reload needed here */
}

/* ── SSH file change polling ────────────────────────────────────────── */

/* Context for batched stat polling — tracks which tabs were checked */
typedef struct {
    EdApp *app;
    GPtrArray *tabs_snapshot;  /* array of page_widget pointers */
    gint64 *old_mtimes;        /* parallel array of old mtimes */
    guint count;
} SshBatchStatCtx;

static void on_ssh_batch_stat_finish(GObject *source G_GNUC_UNUSED,
                                      GAsyncResult *result, gpointer data)
{
    SshBatchStatCtx *ctx = data;
    GError *err = NULL;
    char *output = ssh_run_async_finish(result, &err);

    if (!output) {
        g_clear_error(&err);
        goto cleanup;
    }

    /* parse output — one mtime per line, matching order of tabs_snapshot */
    char **lines = g_strsplit(g_strstrip(output), "\n", -1);
    g_free(output);

    for (guint i = 0; i < ctx->count && lines[i]; i++) {
        gint64 new_mtime = g_ascii_strtoll(lines[i], NULL, 10);
        if (new_mtime <= 0) continue;

        GtkWidget *pw = g_ptr_array_index(ctx->tabs_snapshot, i);

        TabInfo *tab = find_tab_by_widget(ctx->app, pw);
        if (!tab) continue;

        if (ctx->old_mtimes[i] > 0 && new_mtime != ctx->old_mtimes[i]
            && !tab->modified) {
            tab->remote_mtime = new_mtime;
            reload_tab_if_changed(ctx->app, tab);
        } else {
            tab->remote_mtime = new_mtime;
        }
    }

    g_strfreev(lines);

cleanup:
    g_ptr_array_unref(ctx->tabs_snapshot);
    g_free(ctx->old_mtimes);
    g_free(ctx);
}

static gboolean on_ssh_poll_tick(gpointer data)
{
    EdApp *app = data;
    if (!app->ssh_connected) {
        app->ssh_poll_id = 0;
        return G_SOURCE_REMOVE;
    }

    /* collect all SSH tabs with filepaths */
    GPtrArray *tabs_pw = g_ptr_array_new();
    GString *cmd = g_string_new("");
    guint count = 0;

    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app->tabs, i);
        if (!t->filepath || t->modified) continue;

        char *q = g_shell_quote(t->filepath);
        if (count > 0)
            g_string_append(cmd, "; ");
        g_string_append_printf(cmd, "stat -c %%Y %s 2>/dev/null || echo 0", q);
        g_free(q);

        g_ptr_array_add(tabs_pw, t->page_widget);
        count++;
    }

    if (count == 0) {
        g_ptr_array_unref(tabs_pw);
        g_string_free(cmd, TRUE);
        return G_SOURCE_CONTINUE;
    }

    /* save old mtimes */
    gint64 *old_mtimes = g_new0(gint64, count);
    for (guint i = 0; i < count; i++) {
        GtkWidget *pw = g_ptr_array_index(tabs_pw, i);
        TabInfo *t = find_tab_by_widget(app, pw);
        if (t) old_mtimes[i] = t->remote_mtime;
    }

    SshBatchStatCtx *ctx = g_new0(SshBatchStatCtx, 1);
    ctx->app = app;
    ctx->tabs_snapshot = tabs_pw;
    ctx->old_mtimes = old_mtimes;
    ctx->count = count;

    char *cmd_str = g_string_free(cmd, FALSE);
    ssh_run_async(app, cmd_str, on_ssh_batch_stat_finish, ctx);
    g_free(cmd_str);

    return G_SOURCE_CONTINUE;
}

void start_ssh_file_polling(EdApp *app)
{
    if (app->ssh_poll_id) return;
    app->ssh_poll_id = g_timeout_add(2000, on_ssh_poll_tick, app);
}

void stop_ssh_file_polling(EdApp *app)
{
    if (app->ssh_poll_id) {
        g_source_remove(app->ssh_poll_id);
        app->ssh_poll_id = 0;
    }
}

/* ── Async local file I/O ──────────────────────────────────────────── */

/* ── Streamed local file reading ────────────────────────────────────── */

/* Simple one-shot async load — used for auto-reload on file change */
static void on_local_file_read_finish(GObject *source, GAsyncResult *result,
                                      gpointer data)
{
    AsyncLoadCtx *ctx = data;
    GFile *gfile = G_FILE(source);
    GError *err = NULL;
    char *contents = NULL;
    gsize len = 0;

    if (!g_file_load_contents_finish(gfile, result, &contents, &len, NULL, &err)) {
        g_warning("Async read failed: %s", err->message);
        g_error_free(err);
        g_free(ctx);
        return;
    }

    finish_load_into_tab(ctx->app, ctx->page_widget, contents, len, ctx->large_file);
    g_free(ctx);
}

typedef struct {
    AsyncLoadCtx *load_ctx;
    GInputStream *stream;
    GByteArray *accum;
    gint64 total_size; /* for progress, -1 if unknown */
} LocalStreamCtx;

static void local_stream_read_next(LocalStreamCtx *lctx);

static void on_local_stream_chunk(GObject *source, GAsyncResult *result,
                                   gpointer data)
{
    LocalStreamCtx *lctx = data;
    GError *err = NULL;
    GBytes *bytes = g_input_stream_read_bytes_finish(
        G_INPUT_STREAM(source), result, &err);

    if (!bytes || g_bytes_get_size(bytes) == 0) {
        if (bytes) g_bytes_unref(bytes);
        g_clear_error(&err);

        char *contents = g_strndup((char *)lctx->accum->data, lctx->accum->len);
        gsize len = lctx->accum->len;

        finish_load_into_tab(lctx->load_ctx->app, lctx->load_ctx->page_widget,
                             contents, len, lctx->load_ctx->large_file);

        g_byte_array_free(lctx->accum, TRUE);
        g_object_unref(lctx->stream);
        g_free(lctx->load_ctx);
        g_free(lctx);
        return;
    }

    gsize chunk_size;
    const guint8 *chunk_data = g_bytes_get_data(bytes, &chunk_size);
    g_byte_array_append(lctx->accum, chunk_data, chunk_size);
    g_bytes_unref(bytes);

    /* progress feedback for large files (>1 MB accumulated) */
    if (lctx->accum->len > 1024 * 1024) {
        double mb = lctx->accum->len / (1024.0 * 1024.0);
        TabInfo *t = find_tab_by_widget(lctx->load_ctx->app, lctx->load_ctx->page_widget);
        if (t) {
            g_signal_handlers_block_by_func(t->buffer, on_buffer_changed, t);
            char progress[64];
            if (lctx->total_size > 0) {
                double pct = 100.0 * lctx->accum->len / lctx->total_size;
                snprintf(progress, sizeof(progress),
                         "Loading… %.1f MB (%.0f%%)", mb, pct);
            } else {
                snprintf(progress, sizeof(progress),
                         "Loading… %.1f MB", mb);
            }
            gtk_text_buffer_set_text(GTK_TEXT_BUFFER(t->buffer), progress, -1);
            g_signal_handlers_unblock_by_func(t->buffer, on_buffer_changed, t);
        }
    }

    local_stream_read_next(lctx);
}

static void local_stream_read_next(LocalStreamCtx *lctx)
{
    g_input_stream_read_bytes_async(lctx->stream, STREAM_CHUNK_SIZE,
                                    G_PRIORITY_DEFAULT, NULL,
                                    on_local_stream_chunk, lctx);
}

static void on_local_file_opened(GObject *source, GAsyncResult *result,
                                  gpointer data)
{
    AsyncLoadCtx *ctx = data;
    GFile *gfile = G_FILE(source);
    GError *err = NULL;
    GFileInputStream *fis = g_file_read_finish(gfile, result, &err);

    if (!fis) {
        g_warning("Failed to open file: %s", err->message);
        g_error_free(err);
        g_free(ctx);
        return;
    }

    LocalStreamCtx *lctx = g_new0(LocalStreamCtx, 1);
    lctx->load_ctx = ctx;
    lctx->stream = G_INPUT_STREAM(fis); /* takes ownership */
    lctx->accum = g_byte_array_new();
    lctx->total_size = ctx->total_size;

    local_stream_read_next(lctx);
}

void open_file_in_tab(EdApp *app, const char *filepath)
{
    /* check if already open */
    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app->tabs, i);
        if (t->filepath && strcmp(t->filepath, filepath) == 0) {
            int page = gtk_notebook_page_num(GTK_NOTEBOOK(app->notebook), t->page_widget);
            if (page >= 0)
                gtk_notebook_set_current_page(GTK_NOTEBOOK(app->notebook), page);
            return;
        }
    }

    /* file size guard */
    struct stat st;
    gboolean have_stat = (stat(filepath, &st) == 0);
    if (have_stat && st.st_size > FILE_SIZE_MAX) {
        g_warning("File too large (%ld bytes): %s", (long)st.st_size, filepath);
        return;
    }
    /* huge files (>50 MB) → mmap virtual viewer */
    if (have_stat && st.st_size > FILE_SIZE_HUGE) {
        open_huge_file_in_tab(app, filepath);
        return;
    }
    gboolean large_file = (have_stat && st.st_size > FILE_SIZE_WARN);

    /* create tab immediately with "Loading..." placeholder */
    int idx = add_new_tab(app, filepath);
    TabInfo *tab = get_tab(app, idx);
    g_signal_handlers_block_by_func(tab->buffer, on_buffer_changed, tab);
    gtk_text_buffer_set_text(GTK_TEXT_BUFFER(tab->buffer), "Loading…", -1);
    g_signal_handlers_unblock_by_func(tab->buffer, on_buffer_changed, tab);

    AsyncLoadCtx *ctx = g_new0(AsyncLoadCtx, 1);
    ctx->app = app;
    ctx->page_widget = tab->page_widget;
    ctx->large_file = large_file;
    ctx->total_size = have_stat ? st.st_size : -1;

    GFile *gfile = g_file_new_for_path(filepath);
    g_file_read_async(gfile, G_PRIORITY_DEFAULT, NULL,
                      on_local_file_opened, ctx);
    g_object_unref(gfile);
}

/* ── Async remote file I/O ─────────────────────────────────────────── */

/* Async callback for mtime fetch after remote file load */
static void on_remote_mtime_finish(GObject *source G_GNUC_UNUSED,
                                    GAsyncResult *result, gpointer data)
{
    AsyncRemoteCtx *ctx = data;
    GError *err = NULL;
    char *output = ssh_run_async_finish(result, &err);

    if (output) {
        gint64 mt = g_ascii_strtoll(g_strstrip(output), NULL, 10);
        if (mt > 0) {
            TabInfo *t = find_tab_by_widget(ctx->app, ctx->page_widget);
            if (t) t->remote_mtime = mt;
        }
        g_free(output);
    } else {
        g_clear_error(&err);
    }

    g_free(ctx->filepath);
    g_free(ctx);
}

/* ── Streamed SSH file reading ──────────────────────────────────────── */

typedef struct {
    AsyncRemoteCtx *remote_ctx;
    GSubprocess *proc;
    GInputStream *stream;
    GByteArray *accum;
} StreamReadCtx;

static void stream_read_next_chunk(StreamReadCtx *sctx);

static void on_stream_chunk_ready(GObject *source, GAsyncResult *result,
                                   gpointer data)
{
    StreamReadCtx *sctx = data;
    GError *err = NULL;
    GBytes *bytes = g_input_stream_read_bytes_finish(
        G_INPUT_STREAM(source), result, &err);

    if (!bytes || g_bytes_get_size(bytes) == 0) {
        /* EOF or error — finalize */
        if (bytes) g_bytes_unref(bytes);
        g_clear_error(&err);

        /* done reading — assemble result */
        char *contents = g_strndup((char *)sctx->accum->data, sctx->accum->len);
        gsize len = sctx->accum->len;

        finish_load_into_tab(sctx->remote_ctx->app,
                             sctx->remote_ctx->page_widget,
                             contents, len,
                             sctx->remote_ctx->large_file);

        /* fetch mtime asynchronously */
        if (sctx->remote_ctx->filepath) {
            char *q = g_shell_quote(sctx->remote_ctx->filepath);
            char *stat_cmd = g_strdup_printf("stat -c %%Y %s 2>/dev/null", q);
            g_free(q);
            ssh_run_async(sctx->remote_ctx->app, stat_cmd,
                          on_remote_mtime_finish, sctx->remote_ctx);
            g_free(stat_cmd);
        } else {
            g_free(sctx->remote_ctx->filepath);
            g_free(sctx->remote_ctx);
        }

        g_byte_array_free(sctx->accum, TRUE);
        g_object_unref(sctx->proc);
        g_free(sctx);
        return;
    }

    /* accumulate chunk */
    gsize chunk_size;
    const guint8 *chunk_data = g_bytes_get_data(bytes, &chunk_size);
    g_byte_array_append(sctx->accum, chunk_data, chunk_size);
    g_bytes_unref(bytes);

    /* update tab with download progress */
    {
        double mb = sctx->accum->len / (1024.0 * 1024.0);
        TabInfo *t = find_tab_by_widget(sctx->remote_ctx->app, sctx->remote_ctx->page_widget);
        if (t) {
            g_signal_handlers_block_by_func(t->buffer, on_buffer_changed, t);
            char progress[64];
            snprintf(progress, sizeof(progress), "Loading… %.1f MB", mb);
            gtk_text_buffer_set_text(GTK_TEXT_BUFFER(t->buffer), progress, -1);
            g_signal_handlers_unblock_by_func(t->buffer, on_buffer_changed, t);
        }
    }

    /* read next chunk */
    stream_read_next_chunk(sctx);
}

static void stream_read_next_chunk(StreamReadCtx *sctx)
{
    g_input_stream_read_bytes_async(sctx->stream, STREAM_CHUNK_SIZE,
                                    G_PRIORITY_DEFAULT, NULL,
                                    on_stream_chunk_ready, sctx);
}

static void start_streamed_remote_read(AsyncRemoteCtx *ctx)
{
    char *q_path = g_shell_quote(ctx->filepath);
    char *remote_cmd = g_strdup_printf("cat %s", q_path);
    g_free(q_path);

    GSubprocess *proc = ssh_spawn_for_stdout(ctx->app, remote_cmd);
    g_free(remote_cmd);

    if (!proc) {
        g_warning("Failed to spawn SSH for %s", ctx->filepath);
        g_free(ctx->filepath);
        g_free(ctx);
        return;
    }

    StreamReadCtx *sctx = g_new0(StreamReadCtx, 1);
    sctx->remote_ctx = ctx;
    sctx->proc = proc; /* takes ownership */
    sctx->stream = g_subprocess_get_stdout_pipe(proc);
    sctx->accum = g_byte_array_new();

    stream_read_next_chunk(sctx);
}

/* Async callback for remote file size check — decides whether to proceed with cat */
static void on_remote_stat_size_finish(GObject *source G_GNUC_UNUSED,
                                        GAsyncResult *result, gpointer data)
{
    AsyncRemoteCtx *ctx = data;
    GError *err = NULL;
    char *output = ssh_run_async_finish(result, &err);

    if (output) {
        gint64 size = g_ascii_strtoll(g_strstrip(output), NULL, 10);
        g_free(output);

        if (size > FILE_SIZE_HUGE) {
            g_warning("Remote file too large (%ld bytes): %s",
                      (long)size, ctx->filepath);
            /* update tab to show error */
            TabInfo *t = find_tab_by_widget(ctx->app, ctx->page_widget);
            if (t) {
                g_signal_handlers_block_by_func(t->buffer, on_buffer_changed, t);
                gtk_text_buffer_set_text(GTK_TEXT_BUFFER(t->buffer),
                    "Remote file too large (>50 MB)", -1);
                g_signal_handlers_unblock_by_func(t->buffer, on_buffer_changed, t);
            }
            g_free(ctx->filepath);
            g_free(ctx);
            return;
        }

        /* mark as large file so finish_load_into_tab disables highlighting */
        if (size > FILE_SIZE_WARN)
            ctx->large_file = TRUE;
    } else {
        /* stat failed — proceed anyway (file may not support stat) */
        g_clear_error(&err);
    }

    /* proceed to read the file via streamed download */
    start_streamed_remote_read(ctx);
}

void open_remote_file_in_tab(EdApp *app, const char *filepath)
{
    /* check if already open */
    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app->tabs, i);
        if (t->filepath && strcmp(t->filepath, filepath) == 0) {
            int page = gtk_notebook_page_num(GTK_NOTEBOOK(app->notebook), t->page_widget);
            if (page >= 0)
                gtk_notebook_set_current_page(GTK_NOTEBOOK(app->notebook), page);
            return;
        }
    }

    /* create tab immediately */
    int idx = add_new_tab(app, filepath);
    TabInfo *tab = get_tab(app, idx);
    g_signal_handlers_block_by_func(tab->buffer, on_buffer_changed, tab);
    gtk_text_buffer_set_text(GTK_TEXT_BUFFER(tab->buffer), "Loading…", -1);
    g_signal_handlers_unblock_by_func(tab->buffer, on_buffer_changed, tab);

    AsyncRemoteCtx *ctx = g_new0(AsyncRemoteCtx, 1);
    ctx->app = app;
    ctx->page_widget = tab->page_widget;
    ctx->filepath = g_strdup(filepath);

    /* first check file size asynchronously, then read */
    char *q_path = g_shell_quote(filepath);
    char *stat_cmd = g_strdup_printf("stat -c %%s %s 2>/dev/null", q_path);
    g_free(q_path);
    ssh_run_async(app, stat_cmd, on_remote_stat_size_finish, ctx);
    g_free(stat_cmd);
}

/* ── Mmap virtual viewer for huge files ─────────────────────────────── */

static void on_mmap_index_finish(GObject *source, GAsyncResult *result, gpointer data);

/* Build line offset index from mmap'd data */
typedef struct {
    char *data;
    gsize size;
    gsize *offsets;   /* result */
    guint  count;     /* result */
} MmapIndexCtx;

static void mmap_index_thread(GTask *task, gpointer source G_GNUC_UNUSED,
                               gpointer tdata, GCancellable *cancel G_GNUC_UNUSED)
{
    MmapIndexCtx *ctx = tdata;
    guint count = 1;
    for (gsize i = 0; i < ctx->size; i++) {
        if (ctx->data[i] == '\n')
            count++;
    }
    ctx->offsets = g_new(gsize, count + 1);
    ctx->offsets[0] = 0;
    guint idx = 1;
    for (gsize i = 0; i < ctx->size; i++) {
        if (ctx->data[i] == '\n' && idx < count)
            ctx->offsets[idx++] = i + 1;
    }
    ctx->count = count;
    g_task_return_boolean(task, TRUE);
}

/* Load a window of lines from the mmap into the buffer */
static void mmap_load_visible_window(TabInfo *tab, guint center_line)
{
    guint half = MMAP_WINDOW_LINES / 2;
    guint start = center_line > half ? center_line - half : 0;
    guint end = start + MMAP_WINDOW_LINES;
    if (end > tab->mmap_line_count) {
        end = tab->mmap_line_count;
        if (end > MMAP_WINDOW_LINES)
            start = end - MMAP_WINDOW_LINES;
        else
            start = 0;
    }

    /* skip if already showing this range */
    if (start == tab->mmap_visible_start && end == tab->mmap_visible_end)
        return;

    tab->mmap_visible_start = start;
    tab->mmap_visible_end = end;

    /* extract text from mmap */
    gsize byte_start = tab->mmap_line_offsets[start];
    gsize byte_end = (end < tab->mmap_line_count)
        ? tab->mmap_line_offsets[end]
        : tab->mmap_size;
    gsize len = byte_end - byte_start;

    /* block signals, set text, unblock */
    g_signal_handlers_block_by_func(tab->buffer, on_buffer_changed, tab);

    char *chunk = g_strndup(tab->mmap_data + byte_start, len);
    if (!g_utf8_validate(chunk, len, NULL)) {
        char *valid = g_utf8_make_valid(chunk, len);
        g_free(chunk);
        chunk = valid;
    }
    gtk_text_buffer_set_text(GTK_TEXT_BUFFER(tab->buffer), chunk, -1);
    g_free(chunk);

    g_signal_handlers_unblock_by_func(tab->buffer, on_buffer_changed, tab);

    /* update info bar */
    if (tab->mmap_info_bar) {
        char info[128];
        double mb = tab->mmap_size / (1024.0 * 1024.0);
        snprintf(info, sizeof(info), "Lines %u–%u of %u  (%.1f MB, read-only)",
                 start + 1, end, tab->mmap_line_count, mb);
        gtk_label_set_text(GTK_LABEL(tab->mmap_info_bar), info);
    }
}

/* Called when the scrollbar adjustment value changes */
static void on_mmap_scroll_changed(GtkAdjustment *adj, gpointer data)
{
    TabInfo *tab = data;
    if (!tab->mmap_data) return;

    double value = gtk_adjustment_get_value(adj);
    double page = gtk_adjustment_get_page_size(adj);

    GtkTextBuffer *buf = GTK_TEXT_BUFFER(tab->buffer);
    int buf_lines = gtk_text_buffer_get_line_count(buf);
    if (buf_lines <= 0) return;

    /* center of viewport in buffer lines */
    double center_frac = (value + page / 2.0) /
        (gtk_adjustment_get_upper(adj) - gtk_adjustment_get_lower(adj) + 1);
    int buf_center = (int)(center_frac * buf_lines);
    if (buf_center < 0) buf_center = 0;

    /* map buffer center to mmap line */
    guint mmap_center = tab->mmap_visible_start + (guint)buf_center;
    if (mmap_center >= tab->mmap_line_count)
        mmap_center = tab->mmap_line_count - 1;

    /* check if we're near the edge of the loaded window */
    guint margin = MMAP_WINDOW_LINES / 4;
    if (mmap_center < tab->mmap_visible_start + margin ||
        mmap_center > tab->mmap_visible_end - margin) {
        mmap_load_visible_window(tab, mmap_center);
    }
}

/* Clean up mmap resources for a tab */
static void mmap_cleanup(TabInfo *tab)
{
    if (tab->mmap_data) {
        munmap(tab->mmap_data, tab->mmap_size);
        tab->mmap_data = NULL;
    }
    g_free(tab->mmap_line_offsets);
    tab->mmap_line_offsets = NULL;
    tab->mmap_line_count = 0;
    if (tab->mmap_adj_handler && tab->scrolled) {
        GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(
            GTK_SCROLLED_WINDOW(tab->scrolled));
        if (adj)
            g_signal_handler_disconnect(adj, tab->mmap_adj_handler);
        tab->mmap_adj_handler = 0;
    }
}

void open_huge_file_in_tab(EdApp *app, const char *filepath)
{
    /* check if already open */
    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app->tabs, i);
        if (t->filepath && strcmp(t->filepath, filepath) == 0) {
            int page = gtk_notebook_page_num(GTK_NOTEBOOK(app->notebook), t->page_widget);
            if (page >= 0)
                gtk_notebook_set_current_page(GTK_NOTEBOOK(app->notebook), page);
            return;
        }
    }

    /* mmap the file */
    int fd = open(filepath, O_RDONLY);
    if (fd < 0) {
        g_warning("Cannot open huge file: %s", filepath);
        return;
    }

    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size <= 0) {
        close(fd);
        return;
    }

    char *data = mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (data == MAP_FAILED) {
        g_warning("mmap failed for %s: %s", filepath, g_strerror(errno));
        /* fall back to showing error in a tab */
        int eidx = add_new_tab(app, filepath);
        TabInfo *etab = get_tab(app, eidx);
        g_signal_handlers_block_by_func(etab->buffer, on_buffer_changed, etab);
        gtk_text_buffer_set_text(GTK_TEXT_BUFFER(etab->buffer),
            "Error: could not memory-map this file", -1);
        g_signal_handlers_unblock_by_func(etab->buffer, on_buffer_changed, etab);
        gtk_text_view_set_editable(GTK_TEXT_VIEW(etab->view), FALSE);
        return;
    }

    /* advise sequential access for index build */
    madvise(data, st.st_size, MADV_SEQUENTIAL);

    /* create tab */
    int idx = add_new_tab(app, filepath);
    TabInfo *tab = get_tab(app, idx);

    /* configure for read-only viewing */
    tab->mmap_data = data;
    tab->mmap_size = st.st_size;

    /* make read-only: no editing, no undo, no highlighting */
    gtk_text_view_set_editable(GTK_TEXT_VIEW(tab->view), FALSE);
    gtk_source_buffer_set_highlight_syntax(tab->buffer, FALSE);
    gtk_source_buffer_set_language(tab->buffer, NULL);

    /* add info bar at the top of the overlay */
    tab->mmap_info_bar = gtk_label_new("Building line index…");
    gtk_widget_add_css_class(tab->mmap_info_bar, "dim-label");
    gtk_widget_set_halign(tab->mmap_info_bar, GTK_ALIGN_START);
    gtk_widget_set_valign(tab->mmap_info_bar, GTK_ALIGN_START);
    gtk_widget_set_margin_start(tab->mmap_info_bar, 8);
    gtk_widget_set_margin_top(tab->mmap_info_bar, 4);
    gtk_overlay_add_overlay(GTK_OVERLAY(tab->page_widget), tab->mmap_info_bar);

    /* update tab label with file size indicator */
    {
        char *basename = g_path_get_basename(filepath);
        double mb = st.st_size / (1024.0 * 1024.0);
        char label[256];
        snprintf(label, sizeof(label), "%s (%.0f MB)", basename, mb);
        gtk_label_set_text(GTK_LABEL(tab->label), label);
        g_free(basename);
    }

    /* build line index asynchronously */
    MmapIndexCtx *ictx = g_new0(MmapIndexCtx, 1);
    ictx->data = data;
    ictx->size = st.st_size;

    GTask *task = g_task_new(NULL, NULL, on_mmap_index_finish, tab);
    g_task_set_task_data(task, ictx, NULL);
    g_task_run_in_thread(task, mmap_index_thread);
    g_object_unref(task);
}

static void on_mmap_index_finish(GObject *source G_GNUC_UNUSED,
                                  GAsyncResult *result, gpointer data)
{
    TabInfo *tab = data;
    GTask *task = G_TASK(result);
    MmapIndexCtx *ictx = g_task_get_task_data(task);

    tab->mmap_line_offsets = ictx->offsets;
    tab->mmap_line_count = ictx->count;
    g_free(ictx);

    /* switch to random access after index is built */
    madvise(tab->mmap_data, tab->mmap_size, MADV_RANDOM);

    /* load initial window */
    mmap_load_visible_window(tab, 0);

    /* connect to scroll adjustment for virtual scrolling */
    GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment(
        GTK_SCROLLED_WINDOW(tab->scrolled));
    tab->mmap_adj_handler = g_signal_connect(adj, "value-changed",
        G_CALLBACK(on_mmap_scroll_changed), tab);
}

/* ── Save ──────────────────────────────────────────────────────────── */

typedef struct {
    char *text;
    TabInfo *tab;
} RemoteSaveCtx;

static void on_remote_save_finish(GObject *source, GAsyncResult *result,
                                  gpointer data)
{
    RemoteSaveCtx *ctx = data;
    GSubprocess *proc = G_SUBPROCESS(source);
    GError *err = NULL;
    if (!g_subprocess_communicate_utf8_finish(proc, result, NULL, NULL, &err)) {
        g_warning("Remote save failed: %s", err->message);
        g_error_free(err);
    } else if (g_subprocess_get_successful(proc)) {
        ctx->tab->modified = FALSE;
        update_tab_label(ctx->tab);
    } else {
        g_warning("Remote save: SSH process exited with error");
    }
    g_free(ctx->text);
    g_free(ctx);
}

void save_current_tab(EdApp *app)
{
    TabInfo *tab = get_current_tab(app);
    if (!tab) return;

    /* mmap tabs are read-only */
    if (tab->mmap_data) return;

    if (!tab->filepath) {
        save_as_current_tab(app);
        return;
    }

    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(GTK_TEXT_BUFFER(tab->buffer), &start, &end);
    char *text = gtk_text_buffer_get_text(GTK_TEXT_BUFFER(tab->buffer),
                                          &start, &end, FALSE);

    if (app->ssh_connected) {
        /* build remote save command with proper quoting */
        char *q_path = g_shell_quote(tab->filepath);
        char *remote_cmd = g_strdup_printf("cat > %s", q_path);
        g_free(q_path);
        char *cmd_str = ssh_build_cmd(app, remote_cmd);
        g_free(remote_cmd);

        GError *err = NULL;
        char **argv = NULL;
        if (!g_shell_parse_argv(cmd_str, NULL, &argv, &err)) {
            g_warning("Cannot parse save command: %s", err->message);
            g_error_free(err);
            g_free(cmd_str);
            g_free(text);
            return;
        }
        g_free(cmd_str);

        GSubprocessLauncher *launcher = g_subprocess_launcher_new(
            G_SUBPROCESS_FLAGS_STDIN_PIPE);
        GSubprocess *proc = g_subprocess_launcher_spawnv(launcher,
            (const char * const *)argv, &err);
        g_object_unref(launcher);
        g_strfreev(argv);

        if (proc) {
            RemoteSaveCtx *ctx = g_new0(RemoteSaveCtx, 1);
            ctx->text = text;
            ctx->tab = tab;
            g_subprocess_communicate_utf8_async(proc, text, NULL,
                                                 on_remote_save_finish, ctx);
            g_object_unref(proc);
            return; /* text freed in callback */
        } else {
            g_warning("Cannot spawn save process: %s", err->message);
            g_error_free(err);
        }
    } else {
        GError *err = NULL;
        if (!g_file_set_contents(tab->filepath, text, -1, &err)) {
            g_warning("Cannot save %s: %s", tab->filepath, err->message);
            g_error_free(err);
        }
    }

    tab->modified = FALSE;
    update_tab_label(tab);
    g_free(text);
}

/* ── Editor settings (font + line numbers) ─────────────────────────── */

void apply_editor_settings(EdApp *app)
{
    static GtkCssProvider *font_css = NULL;
    if (!font_css) {
        font_css = gtk_css_provider_new();
        gtk_style_context_add_provider_for_display(
            gdk_display_get_default(),
            GTK_STYLE_PROVIDER(font_css),
            GTK_STYLE_PROVIDER_PRIORITY_USER);
    }
    char css_buf[512];
    snprintf(css_buf, sizeof(css_buf),
             "textview { font-family: \"%s\"; font-size: %dpt; }",
             app->editor_font, app->editor_font_size);
    gtk_css_provider_load_from_string(font_css, css_buf);

    /* gutter line-number font — applied per-renderer */
    static GtkCssProvider *gutter_css = NULL;
    if (!gutter_css) {
        gutter_css = gtk_css_provider_new();
        gtk_style_context_add_provider_for_display(
            gdk_display_get_default(),
            GTK_STYLE_PROVIDER(gutter_css),
            GTK_STYLE_PROVIDER_PRIORITY_USER + 1);
    }
    char gutter_buf[256];
    snprintf(gutter_buf, sizeof(gutter_buf),
             "gutterrenderer { font-family: \"%s\"; font-size: %dpt; }",
             app->editor_font, app->line_number_font_size);
    gtk_css_provider_load_from_string(gutter_css, gutter_buf);

    /* apply line numbers + line spacing + current line highlight to all tabs */
    int extra_px = (int)((app->line_height - 1.0) * app->editor_font_size + 0.5);
    if (extra_px < 0) extra_px = 0;
    int above = extra_px / 2;
    int below = extra_px - above;
    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app->tabs, i);
        gtk_source_view_set_show_line_numbers(t->view, app->show_line_numbers);
        gtk_text_view_set_pixels_above_lines(GTK_TEXT_VIEW(t->view), above);
        gtk_text_view_set_pixels_below_lines(GTK_TEXT_VIEW(t->view), below);
    }
    update_current_line_highlight(app);
    apply_style_scheme(app);
}

/* ── Status bar ────────────────────────────────────────────────────── */

void update_statusbar(EdApp *app)
{
    if (!app->lang_label) return;
    TabInfo *tab = get_current_tab(app);
    if (!tab) {
        gtk_label_set_text(GTK_LABEL(app->lang_label), "Plain Text");
        if (app->pos_label)
            gtk_label_set_text(GTK_LABEL(app->pos_label), "");
        return;
    }
    GtkSourceLanguage *lang = gtk_source_buffer_get_language(tab->buffer);
    const char *name = lang ? gtk_source_language_get_name(lang) : "Plain Text";
    gtk_label_set_text(GTK_LABEL(app->lang_label), name);

    if (app->pos_label) {
        GtkTextIter iter;
        gtk_text_buffer_get_iter_at_mark(GTK_TEXT_BUFFER(tab->buffer), &iter,
            gtk_text_buffer_get_insert(GTK_TEXT_BUFFER(tab->buffer)));
        int line = gtk_text_iter_get_line(&iter) + 1;
        int col = gtk_text_iter_get_line_offset(&iter) + 1;
        char buf[64];
        snprintf(buf, sizeof(buf), "Ln %d, Col %d", line, col);
        gtk_label_set_text(GTK_LABEL(app->pos_label), buf);
    }
}

/* ── Style scheme ──────────────────────────────────────────────────── */

void apply_style_scheme(EdApp *app)
{
    GtkSourceStyleSchemeManager *sm = gtk_source_style_scheme_manager_get_default();
    GtkSourceStyleScheme *scheme =
        gtk_source_style_scheme_manager_get_scheme(sm, app->style_scheme);
    if (!scheme) return;

    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app->tabs, i);
        gtk_source_buffer_set_style_scheme(t->buffer, scheme);
    }
}

/* ── Open file dialog (GtkFileDialog) ──────────────────────────────── */

/* ── Custom fast file dialog (no portal) ──────────────────────────── */

G_GNUC_BEGIN_IGNORE_DEPRECATIONS
static void on_custom_open_response(GtkDialog *dialog, int response, gpointer data)
{
    EdApp *app = data;
    if (response == GTK_RESPONSE_ACCEPT) {
        GtkFileChooser *chooser = GTK_FILE_CHOOSER(dialog);
        GFile *file = gtk_file_chooser_get_file(chooser);
        if (file) {
            char *path = g_file_get_path(file);
            if (path) {
                open_file_in_tab(app, path);
                g_free(path);
            }
            g_object_unref(file);
        }
    }
    gtk_window_destroy(GTK_WINDOW(dialog));
}

G_GNUC_BEGIN_IGNORE_DEPRECATIONS
void open_file_dialog(EdApp *app)
{
    GtkWidget *dialog = gtk_file_chooser_dialog_new(
        "Open File", GTK_WINDOW(app->window),
        GTK_FILE_CHOOSER_ACTION_OPEN,
        "_Cancel", GTK_RESPONSE_CANCEL,
        "_Open", GTK_RESPONSE_ACCEPT,
        NULL);
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dialog), 800, 500);
    g_signal_connect(dialog, "response",
                     G_CALLBACK(on_custom_open_response), app);
    gtk_window_present(GTK_WINDOW(dialog));
}
G_GNUC_END_IGNORE_DEPRECATIONS

/* ── Save As ───────────────────────────────────────────────────────── */

G_GNUC_BEGIN_IGNORE_DEPRECATIONS
static void on_save_as_response(GtkDialog *dialog, int response, gpointer data)
{
    EdApp *app = data;
    if (response == GTK_RESPONSE_ACCEPT) {
        GtkFileChooser *chooser = GTK_FILE_CHOOSER(dialog);
        GFile *file = gtk_file_chooser_get_file(chooser);
        if (file) {
            char *path = g_file_get_path(file);
            g_object_unref(file);
            if (path) {
                TabInfo *tab = get_current_tab(app);
                if (tab) {
                    g_free(tab->filepath);
                    tab->filepath = path;
                    update_tab_label(tab);

                    GtkSourceLanguageManager *lm = gtk_source_language_manager_get_default();
                    GtkSourceLanguage *lang = gtk_source_language_manager_guess_language(lm, path, NULL);
                    gtk_source_buffer_set_language(tab->buffer, lang);
                    gtk_source_buffer_set_highlight_syntax(tab->buffer, lang != NULL);

                    save_current_tab(app);
                    update_statusbar(app);
                } else {
                    g_free(path);
                }
            }
        }
    }
    gtk_window_destroy(GTK_WINDOW(dialog));
}

G_GNUC_BEGIN_IGNORE_DEPRECATIONS
void save_as_current_tab(EdApp *app)
{
    TabInfo *tab = get_current_tab(app);
    if (!tab) return;

    GtkWidget *dialog = gtk_file_chooser_dialog_new(
        "Save As", GTK_WINDOW(app->window),
        GTK_FILE_CHOOSER_ACTION_SAVE,
        "_Cancel", GTK_RESPONSE_CANCEL,
        "_Save", GTK_RESPONSE_ACCEPT,
        NULL);
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dialog), 800, 500);

    if (tab->filepath) {
        GFile *gf = g_file_new_for_path(tab->filepath);
        gtk_file_chooser_set_file(GTK_FILE_CHOOSER(dialog), gf, NULL);
        g_object_unref(gf);
    }

    g_signal_connect(dialog, "response",
                     G_CALLBACK(on_save_as_response), app);
    gtk_window_present(GTK_WINDOW(dialog));
}
G_GNUC_END_IGNORE_DEPRECATIONS

/* ── Search ────────────────────────────────────────────────────────── */

static void update_match_count(EdApp *app);
static void redraw_match_overlays(EdApp *app);

void ensure_search_context(EdApp *app, TabInfo *tab)
{
    if (tab->search_ctx) return;
    tab->search_ctx = gtk_source_search_context_new(tab->buffer,
                                                     app->search_settings);
    gtk_source_search_context_set_highlight(tab->search_ctx, TRUE);
    g_signal_connect(tab->search_ctx, "notify::occurrences-count",
                     G_CALLBACK(on_occurrences_changed), app);
}

static void rebuild_match_lines_cache(TabInfo *tab)
{
    g_free(tab->match_lines);
    tab->match_lines = NULL;
    tab->match_lines_count = 0;

    if (!tab->search_ctx) return;
    int total = gtk_source_search_context_get_occurrences_count(tab->search_ctx);
    if (total <= 0) return;

    tab->match_lines = g_new(int, total);
    GtkTextBuffer *buf = GTK_TEXT_BUFFER(tab->buffer);
    GtkTextIter doc_start;
    gtk_text_buffer_get_start_iter(buf, &doc_start);

    GtkTextIter match_start = doc_start, match_end;
    gboolean has_wrapped;
    int count = 0;
    while (count < total &&
           gtk_source_search_context_forward(tab->search_ctx,
               &match_start, &match_start, &match_end, &has_wrapped)) {
        tab->match_lines[count++] = gtk_text_iter_get_line(&match_start);
        match_start = match_end;
        if (has_wrapped) break;
    }
    tab->match_lines_count = count;
}

static void draw_match_marks(GtkDrawingArea *area G_GNUC_UNUSED,
                             cairo_t *cr, int width, int height,
                             gpointer data)
{
    TabInfo *tab = data;
    if (tab->match_lines_count <= 0) return;

    int total_lines = gtk_text_buffer_get_line_count(GTK_TEXT_BUFFER(tab->buffer));
    if (total_lines <= 0) return;

    cairo_set_source_rgba(cr, 0.9, 0.8, 0.0, 0.8);
    double tick_h = MAX(2.0, height / (double)total_lines);

    for (int i = 0; i < tab->match_lines_count; i++) {
        double y = ((double)tab->match_lines[i] / total_lines) * height;
        cairo_rectangle(cr, 0, y, width, tick_h);
        cairo_fill(cr);
    }
}

static void update_match_count(EdApp *app)
{
    if (!app->search_count_label) return;
    TabInfo *tab = get_current_tab(app);
    if (!tab || !tab->search_ctx) {
        gtk_label_set_text(GTK_LABEL(app->search_count_label), "");
        return;
    }

    int total = gtk_source_search_context_get_occurrences_count(tab->search_ctx);
    if (total < 0) {
        gtk_label_set_text(GTK_LABEL(app->search_count_label), "…");
        return;
    }
    if (total == 0) {
        const char *text = gtk_editable_get_text(GTK_EDITABLE(app->search_entry));
        if (text && *text)
            gtk_label_set_text(GTK_LABEL(app->search_count_label), "No results");
        else
            gtk_label_set_text(GTK_LABEL(app->search_count_label), "");
        return;
    }

    /* find position of cursor within matches */
    GtkTextIter cursor;
    gtk_text_buffer_get_iter_at_mark(GTK_TEXT_BUFFER(tab->buffer), &cursor,
        gtk_text_buffer_get_insert(GTK_TEXT_BUFFER(tab->buffer)));
    int pos = gtk_source_search_context_get_occurrence_position(
        tab->search_ctx, &cursor, &cursor);

    char buf[64];
    if (pos > 0)
        snprintf(buf, sizeof(buf), "%d of %d", pos, total);
    else
        snprintf(buf, sizeof(buf), "%d matches", total);
    gtk_label_set_text(GTK_LABEL(app->search_count_label), buf);
}

static void redraw_match_overlays(EdApp *app)
{
    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app->tabs, i);
        if (t->match_overlay && t->search_ctx) {
            rebuild_match_lines_cache(t);
            gtk_widget_set_visible(t->match_overlay, t->match_lines_count > 0);
            gtk_widget_queue_draw(t->match_overlay);
        }
    }
}

static void on_occurrences_changed(GtkSourceSearchContext *ctx G_GNUC_UNUSED,
                                   GParamSpec *pspec G_GNUC_UNUSED,
                                   gpointer data)
{
    EdApp *app = data;
    update_match_count(app);
    redraw_match_overlays(app);
}


static void on_forward_finish(GObject *source, GAsyncResult *result,
                               gpointer data)
{
    EdApp *app = data;
    GtkSourceSearchContext *ctx = GTK_SOURCE_SEARCH_CONTEXT(source);
    GtkTextIter match_start, match_end;
    gboolean has_wrapped;

    if (gtk_source_search_context_forward_finish(ctx, result,
            &match_start, &match_end, &has_wrapped, NULL)) {
        GtkTextBuffer *buf = GTK_TEXT_BUFFER(gtk_source_search_context_get_buffer(ctx));
        gtk_text_buffer_select_range(buf, &match_start, &match_end);
        TabInfo *tab = get_current_tab(app);
        if (tab)
            gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(tab->view),
                                          &match_start, 0.2, FALSE, 0, 0);
    }
    update_match_count(app);
}

static void on_backward_finish(GObject *source, GAsyncResult *result,
                                gpointer data)
{
    EdApp *app = data;
    GtkSourceSearchContext *ctx = GTK_SOURCE_SEARCH_CONTEXT(source);
    GtkTextIter match_start, match_end;
    gboolean has_wrapped;

    if (gtk_source_search_context_backward_finish(ctx, result,
            &match_start, &match_end, &has_wrapped, NULL)) {
        GtkTextBuffer *buf = GTK_TEXT_BUFFER(gtk_source_search_context_get_buffer(ctx));
        gtk_text_buffer_select_range(buf, &match_start, &match_end);
        TabInfo *tab = get_current_tab(app);
        if (tab)
            gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(tab->view),
                                          &match_start, 0.2, FALSE, 0, 0);
    }
    update_match_count(app);
}

void search_next(EdApp *app)
{
    TabInfo *tab = get_current_tab(app);
    if (!tab) return;
    ensure_search_context(app, tab);

    GtkTextIter cursor;
    gtk_text_buffer_get_iter_at_mark(GTK_TEXT_BUFFER(tab->buffer), &cursor,
        gtk_text_buffer_get_selection_bound(GTK_TEXT_BUFFER(tab->buffer)));

    gtk_source_search_context_forward_async(tab->search_ctx, &cursor,
                                             NULL, on_forward_finish, app);
}

void search_prev(EdApp *app)
{
    TabInfo *tab = get_current_tab(app);
    if (!tab) return;
    ensure_search_context(app, tab);

    GtkTextIter cursor;
    gtk_text_buffer_get_iter_at_mark(GTK_TEXT_BUFFER(tab->buffer), &cursor,
        gtk_text_buffer_get_insert(GTK_TEXT_BUFFER(tab->buffer)));

    gtk_source_search_context_backward_async(tab->search_ctx, &cursor,
                                              NULL, on_backward_finish, app);
}


void show_search_bar(EdApp *app)
{
    if (!app->search_revealer) return;
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->search_revealer), TRUE);
    gtk_widget_grab_focus(app->search_entry);

    /* pre-fill with selected text */
    TabInfo *tab = get_current_tab(app);
    if (tab) {
        GtkTextIter sel_start, sel_end;
        if (gtk_text_buffer_get_selection_bounds(GTK_TEXT_BUFFER(tab->buffer),
                                                  &sel_start, &sel_end)) {
            char *sel = gtk_text_buffer_get_text(GTK_TEXT_BUFFER(tab->buffer),
                                                  &sel_start, &sel_end, FALSE);
            if (sel && *sel && !strchr(sel, '\n')) {
                gtk_editable_set_text(GTK_EDITABLE(app->search_entry), sel);
                gtk_editable_select_region(GTK_EDITABLE(app->search_entry), 0, -1);
            }
            g_free(sel);
        }
    }
}

void show_replace_bar(EdApp *app)
{
    show_search_bar(app);
    if (app->replace_row)
        gtk_widget_set_visible(app->replace_row, TRUE);
}

void hide_search_bar(EdApp *app)
{
    if (!app->search_revealer) return;
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->search_revealer), FALSE);
    if (app->replace_row)
        gtk_widget_set_visible(app->replace_row, FALSE);

    /* clear highlights */
    gtk_source_search_settings_set_search_text(app->search_settings, NULL);
    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app->tabs, i);
        gtk_widget_set_visible(t->match_overlay, FALSE);
    }

    TabInfo *tab = get_current_tab(app);
    if (tab)
        gtk_widget_grab_focus(GTK_WIDGET(tab->view));
}

void search_replace_one(EdApp *app)
{
    TabInfo *tab = get_current_tab(app);
    if (!tab || !tab->search_ctx) return;

    const char *replace_text = gtk_editable_get_text(
        GTK_EDITABLE(app->replace_entry));
    if (!replace_text) replace_text = "";

    /* get current selection — if it matches, replace it */
    GtkTextIter sel_start, sel_end;
    if (!gtk_text_buffer_get_selection_bounds(GTK_TEXT_BUFFER(tab->buffer),
                                              &sel_start, &sel_end)) {
        search_next(app);
        return;
    }

    GError *err = NULL;
    gtk_source_search_context_replace(tab->search_ctx,
                                       &sel_start, &sel_end,
                                       replace_text, -1, &err);
    if (err) {
        g_warning("Replace failed: %s", err->message);
        g_error_free(err);
    }
    search_next(app);
}

void search_replace_all(EdApp *app)
{
    TabInfo *tab = get_current_tab(app);
    if (!tab || !tab->search_ctx) return;

    const char *replace_text = gtk_editable_get_text(
        GTK_EDITABLE(app->replace_entry));
    if (!replace_text) replace_text = "";

    GError *err = NULL;
    gtk_source_search_context_replace_all(tab->search_ctx,
                                           replace_text, -1, &err);
    if (err) {
        g_warning("Replace all failed: %s", err->message);
        g_error_free(err);
    }
}

/* ── Global search (grep across files) ─────────────────────────────── */

void on_global_result_clicked(GtkListBox *box G_GNUC_UNUSED,
                               GtkListBoxRow *row, gpointer data)
{
    EdApp *app = data;
    const char *filepath = g_object_get_data(G_OBJECT(row), "filepath");
    int line = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "line"));

    if (!filepath) return;
    open_file_in_tab(app, filepath);

    TabInfo *tab = get_current_tab(app);
    if (tab && tab->buffer) {
        GtkTextIter iter;
        gtk_text_buffer_get_iter_at_line(GTK_TEXT_BUFFER(tab->buffer),
                                          &iter, line - 1);
        gtk_text_buffer_place_cursor(GTK_TEXT_BUFFER(tab->buffer), &iter);
        gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(tab->view),
                                      &iter, 0.2, FALSE, 0, 0);
    }
}

typedef struct {
    EdApp *app;
    char *pattern;
} GlobalSearchCtx;

static void on_global_search_finish(GObject *source G_GNUC_UNUSED,
                                     GAsyncResult *result, gpointer data)
{
    GlobalSearchCtx *ctx = data;
    EdApp *app = ctx->app;
    GError *err = NULL;
    char *output = g_task_propagate_pointer(G_TASK(result), &err);

    /* clear old results */
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(app->global_search_results)))
        gtk_list_box_remove(GTK_LIST_BOX(app->global_search_results), child);

    if (!output || !output[0]) {
        GtkWidget *lbl = gtk_label_new("No results found.");
        gtk_widget_set_halign(lbl, GTK_ALIGN_START);
        gtk_list_box_append(GTK_LIST_BOX(app->global_search_results), lbl);
        g_free(output);
        g_clear_error(&err);
        g_free(ctx->pattern);
        g_free(ctx);
        return;
    }

    char *cwd = g_get_current_dir();
    char **lines = g_strsplit(output, "\n", 500); /* cap at 500 results */
    for (int i = 0; lines[i] && lines[i][0]; i++) {
        /* format: filename:line:content */
        char *colon1 = strchr(lines[i], ':');
        if (!colon1) continue;
        char *colon2 = strchr(colon1 + 1, ':');
        if (!colon2) continue;

        *colon1 = '\0';
        *colon2 = '\0';
        const char *file = lines[i];
        int line = atoi(colon1 + 1);
        const char *content = colon2 + 1;

        /* skip leading whitespace in content */
        while (*content == ' ' || *content == '\t') content++;

        char *display = g_strdup_printf("<b>%s</b>:%d  %s", file, line, content);
        GtkWidget *lbl = gtk_label_new(NULL);
        gtk_label_set_markup(GTK_LABEL(lbl), display);
        gtk_label_set_ellipsize(GTK_LABEL(lbl), PANGO_ELLIPSIZE_END);
        gtk_widget_set_halign(lbl, GTK_ALIGN_START);
        g_free(display);

        char *abspath = g_build_filename(cwd, file, NULL);
        GtkWidget *row_w = gtk_widget_get_parent(lbl);
        /* append first, then get the row */
        gtk_list_box_append(GTK_LIST_BOX(app->global_search_results), lbl);
        row_w = gtk_widget_get_parent(lbl);
        g_object_set_data_full(G_OBJECT(row_w), "filepath", abspath, g_free);
        g_object_set_data(G_OBJECT(row_w), "line", GINT_TO_POINTER(line));
    }
    g_strfreev(lines);
    g_free(output);
    g_free(cwd);
    g_free(ctx->pattern);
    g_free(ctx);
}

static void global_search_thread(GTask *task, gpointer source G_GNUC_UNUSED,
                                   gpointer task_data, GCancellable *cancel G_GNUC_UNUSED)
{
    GlobalSearchCtx *ctx = task_data;
    char *cwd = g_get_current_dir();
    char *argv[] = { "grep", "-rn", "--include=*", "-I",
                     "--max-count=5", ctx->pattern, ".", NULL };
    char *out = NULL;
    gboolean ok = g_spawn_sync(cwd, argv, NULL,
                                G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL,
                                NULL, NULL, &out, NULL, NULL, NULL);
    g_free(cwd);
    if (ok && out)
        g_task_return_pointer(task, out, g_free);
    else {
        g_free(out);
        g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "grep failed");
    }
}

void on_global_search_activate(GtkEntry *entry G_GNUC_UNUSED,
                                gpointer data)
{
    EdApp *app = data;
    const char *text = gtk_editable_get_text(
        GTK_EDITABLE(app->global_search_entry));
    if (!text || !text[0]) return;

    GlobalSearchCtx *ctx = g_new0(GlobalSearchCtx, 1);
    ctx->app = app;
    ctx->pattern = g_strdup(text);

    GTask *task = g_task_new(NULL, NULL, on_global_search_finish, ctx);
    g_task_set_task_data(task, ctx, NULL);
    g_task_run_in_thread(task, global_search_thread);
    g_object_unref(task);
}

/* ── Split view ────────────────────────────────────────────────────── */

void close_split_view(EdApp *app)
{
    if (!app->split_paned) return;

    /* remove split paned, restore notebook as direct child */
    GtkWidget *nb_overlay = gtk_widget_get_first_child(app->editor_overlay);

    /* nb_overlay is the first child of editor_overlay (a box) */
    /* split_paned replaced nb_overlay's child (the notebook) */
    /* restore: remove paned, put notebook back */

    gtk_paned_set_start_child(GTK_PANED(app->split_paned), NULL);
    gtk_paned_set_end_child(GTK_PANED(app->split_paned), NULL);

    /* nb_overlay had split_paned as child; restore notebook */
    gtk_overlay_set_child(GTK_OVERLAY(nb_overlay), app->notebook);

    app->split_paned = NULL;
    app->split_view = NULL;
    app->split_scrolled = NULL;
}

void toggle_split_view(EdApp *app, GtkOrientation orientation)
{
    if (app->split_paned) {
        close_split_view(app);
        return;
    }

    TabInfo *tab = get_current_tab(app);
    if (!tab || !tab->buffer) return;

    /* create a second view on the same buffer */
    app->split_view = GTK_SOURCE_VIEW(gtk_source_view_new_with_buffer(tab->buffer));
    gtk_source_view_set_show_line_numbers(app->split_view,
        app->show_line_numbers);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(app->split_view), TRUE);

    app->split_scrolled = gtk_scrolled_window_new();
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(app->split_scrolled),
                                   GTK_WIDGET(app->split_view));

    /* create paned */
    app->split_paned = gtk_paned_new(orientation);

    /* steal notebook from nb_overlay */
    GtkWidget *nb_overlay = gtk_widget_get_first_child(app->editor_overlay);
    gtk_overlay_set_child(GTK_OVERLAY(nb_overlay), NULL);

    gtk_paned_set_start_child(GTK_PANED(app->split_paned), app->notebook);
    gtk_paned_set_end_child(GTK_PANED(app->split_paned), app->split_scrolled);
    gtk_paned_set_resize_start_child(GTK_PANED(app->split_paned), TRUE);
    gtk_paned_set_resize_end_child(GTK_PANED(app->split_paned), TRUE);

    gtk_overlay_set_child(GTK_OVERLAY(nb_overlay), app->split_paned);

    /* apply editor font to split view */
    apply_editor_settings(app);
}

void show_global_search(EdApp *app)
{
    gtk_revealer_set_reveal_child(
        GTK_REVEALER(app->global_search_revealer), TRUE);
    gtk_widget_grab_focus(app->global_search_entry);
}
