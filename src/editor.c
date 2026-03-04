#include "ed.h"

#define FILE_SIZE_WARN  (10 * 1024 * 1024)   /* 10 MB — disable highlighting */
#define FILE_SIZE_MAX   (50 * 1024 * 1024)   /* 50 MB — refuse to open */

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
} AsyncRemoteCtx;
static void on_remote_file_read_finish(GObject *source, GAsyncResult *result,
                                        gpointer data);

/* ── Helpers ───────────────────────────────────────────────────────── */

TabInfo *get_tab(EdApp *app, int index)
{
    if (index < 0 || (guint)index >= app->tabs->len)
        return NULL;
    return g_ptr_array_index(app->tabs, index);
}

TabInfo *get_current_tab(EdApp *app)
{
    int page = gtk_notebook_get_current_page(GTK_NOTEBOOK(app->notebook));
    if (page < 0) return NULL;
    GtkWidget *page_w = gtk_notebook_get_nth_page(GTK_NOTEBOOK(app->notebook), page);
    if (!page_w) return NULL;
    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app->tabs, i);
        if (t->page_widget == page_w) return t;
    }
    return NULL;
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

/* ── Tab management ────────────────────────────────────────────────── */

/* ── Close tab (unconditional) ──────────────────────────────────────── */

void close_tab_immediate(EdApp *app, TabInfo *tab)
{
    int page = gtk_notebook_page_num(GTK_NOTEBOOK(app->notebook), tab->page_widget);
    if (page < 0) return;

    /* cleanup resources while tab is still valid */
    g_clear_object(&tab->search_ctx);
    g_free(tab->match_lines);
    tab->match_lines = NULL;
    if (tab->file_monitor) {
        g_file_monitor_cancel(tab->file_monitor);
        g_clear_object(&tab->file_monitor);
    }

    /* remove from array FIRST to prevent stale access from switch-page signal */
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

    /* find TabInfo by widget pointer */
    TabInfo *tab = NULL;
    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app->tabs, i);
        if (t->page_widget == page_w) { tab = t; break; }
    }
    if (!tab) return;

    close_tab_with_confirm(app, tab);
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

    GtkWidget *close_btn = gtk_button_new_from_icon_name("window-close-symbolic");
    gtk_widget_add_css_class(close_btn, "flat");
    gtk_widget_add_css_class(close_btn, "tab-close-btn");
    gtk_box_append(GTK_BOX(tab->label_box), close_btn);

    g_ptr_array_add(app->tabs, tab);
    int index = app->tabs->len - 1;

    g_signal_connect(tab->buffer, "changed",
                     G_CALLBACK(on_buffer_changed), tab);
    g_signal_connect_swapped(tab->buffer, "notify::cursor-position",
                              G_CALLBACK(update_statusbar), app);

    g_object_set_data(G_OBJECT(close_btn), "ed-app", app);
    g_object_set_data(G_OBJECT(close_btn), "ed-page", tab->page_widget);
    g_signal_connect(close_btn, "clicked", G_CALLBACK(on_tab_close_clicked), NULL);

    gtk_notebook_append_page(GTK_NOTEBOOK(app->notebook),
                             tab->page_widget, tab->label_box);
    gtk_notebook_set_tab_reorderable(GTK_NOTEBOOK(app->notebook),
                                     tab->page_widget, TRUE);
    gtk_notebook_set_current_page(GTK_NOTEBOOK(app->notebook), index);
    return index;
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
} AsyncLoadCtx;

static void finish_load_into_tab(EdApp *app, GtkWidget *page_w,
                                 char *contents, gsize len,
                                 gboolean large_file)
{
    /* find tab by page widget (index may have shifted) */
    TabInfo *tab = NULL;
    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app->tabs, i);
        if (t->page_widget == page_w) { tab = t; break; }
    }
    if (!tab) { g_free(contents); return; }

    if (!g_utf8_validate(contents, len, NULL)) {
        char *valid = g_utf8_make_valid(contents, len);
        g_free(contents);
        contents = valid;
        len = strlen(contents);
    }

    /* block changed signal during load */
    g_signal_handlers_block_by_func(tab->buffer, on_buffer_changed, tab);

    if (large_file) {
        /* disable syntax highlighting for large files */
        gtk_source_buffer_set_language(tab->buffer, NULL);
        gtk_source_buffer_set_highlight_syntax(tab->buffer, FALSE);
    } else if (tab->filepath) {
        GtkSourceLanguageManager *lm = gtk_source_language_manager_get_default();
        GtkSourceLanguage *lang = gtk_source_language_manager_guess_language(lm, tab->filepath, NULL);
        gtk_source_buffer_set_language(tab->buffer, lang);
        gtk_source_buffer_set_highlight_syntax(tab->buffer, lang != NULL);
    }

    gtk_text_buffer_set_text(GTK_TEXT_BUFFER(tab->buffer), contents, (int)len);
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
        char *q = g_shell_quote(tab->filepath);
        char *cmd = g_strdup_printf("cat %s", q);
        g_free(q);
        AsyncRemoteCtx *ctx = g_new0(AsyncRemoteCtx, 1);
        ctx->app = app;
        ctx->page_widget = tab->page_widget;
        ctx->filepath = g_strdup(tab->filepath);
        ssh_run_async(app, cmd, on_remote_file_read_finish, ctx);
        g_free(cmd);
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

        /* find the tab (it may have been closed) */
        TabInfo *tab = NULL;
        for (guint j = 0; j < ctx->app->tabs->len; j++) {
            TabInfo *t = g_ptr_array_index(ctx->app->tabs, j);
            if (t->page_widget == pw) { tab = t; break; }
        }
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
        for (guint j = 0; j < app->tabs->len; j++) {
            TabInfo *t = g_ptr_array_index(app->tabs, j);
            if (t->page_widget == pw) {
                old_mtimes[i] = t->remote_mtime;
                break;
            }
        }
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

static void on_local_file_read_finish(GObject *source, GAsyncResult *result,
                                      gpointer data)
{
    AsyncLoadCtx *ctx = data;
    GFile *gfile = G_FILE(source);
    GError *err = NULL;
    char *contents = NULL;
    gsize len = 0;

    /* g_file_load_contents_finish gives us the full contents */
    if (!g_file_load_contents_finish(gfile, result, &contents, &len, NULL, &err)) {
        g_warning("Async read failed: %s", err->message);
        g_error_free(err);
        g_free(ctx);
        return;
    }

    finish_load_into_tab(ctx->app, ctx->page_widget, contents, len, ctx->large_file);
    g_free(ctx);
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

    GFile *gfile = g_file_new_for_path(filepath);
    g_file_load_contents_async(gfile, NULL, on_local_file_read_finish, ctx);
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
            for (guint i = 0; i < ctx->app->tabs->len; i++) {
                TabInfo *t = g_ptr_array_index(ctx->app->tabs, i);
                if (t->page_widget == ctx->page_widget) {
                    t->remote_mtime = mt;
                    break;
                }
            }
        }
        g_free(output);
    } else {
        g_clear_error(&err);
    }

    g_free(ctx->filepath);
    g_free(ctx);
}

static void on_remote_file_read_finish(GObject *source G_GNUC_UNUSED,
                                       GAsyncResult *result,
                                       gpointer data)
{
    AsyncRemoteCtx *ctx = data;
    GError *err = NULL;
    char *contents = ssh_run_async_finish(result, &err);

    if (!contents) {
        g_warning("Failed to read remote file %s: %s",
                  ctx->filepath, err ? err->message : "unknown");
        g_clear_error(&err);
        g_free(ctx->filepath);
        g_free(ctx);
        return;
    }

    finish_load_into_tab(ctx->app, ctx->page_widget, contents, strlen(contents), FALSE);

    /* fetch mtime asynchronously (no UI blocking) */
    if (ctx->filepath) {
        char *q = g_shell_quote(ctx->filepath);
        char *stat_cmd = g_strdup_printf("stat -c %%Y %s 2>/dev/null", q);
        g_free(q);

        /* reuse ctx for mtime callback — it still has app, page_widget, filepath */
        ssh_run_async(ctx->app, stat_cmd, on_remote_mtime_finish, ctx);
        g_free(stat_cmd);
        /* ctx freed in on_remote_mtime_finish */
    } else {
        g_free(ctx->filepath);
        g_free(ctx);
    }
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

    char *q_path = g_shell_quote(filepath);
    char *remote_cmd = g_strdup_printf("cat %s", q_path);
    g_free(q_path);
    ssh_run_async(app, remote_cmd, on_remote_file_read_finish, ctx);
    g_free(remote_cmd);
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

    /* apply line numbers + line spacing to all open tabs */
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
    GtkSourceStyleScheme *scheme = gtk_source_style_scheme_manager_get_scheme(sm, app->style_scheme);
    if (!scheme) return;

    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app->tabs, i);
        gtk_source_buffer_set_style_scheme(t->buffer, scheme);
    }
}

/* ── Open file dialog (GtkFileDialog) ──────────────────────────────── */

static void on_file_dialog_open_finish(GObject *source, GAsyncResult *result,
                                       gpointer data)
{
    EdApp *app = data;
    GtkFileDialog *dialog = GTK_FILE_DIALOG(source);
    GFile *file = gtk_file_dialog_open_finish(dialog, result, NULL);
    if (file) {
        char *path = g_file_get_path(file);
        if (path) {
            open_file_in_tab(app, path);
            g_free(path);
        }
        g_object_unref(file);
    }
}

void open_file_dialog(EdApp *app)
{
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Open File");
    gtk_file_dialog_open(dialog, GTK_WINDOW(app->window), NULL,
                         on_file_dialog_open_finish, app);
    g_object_unref(dialog);
}

/* ── Save As ───────────────────────────────────────────────────────── */

static void on_save_as_finish(GObject *source, GAsyncResult *result,
                               gpointer data)
{
    EdApp *app = data;
    GtkFileDialog *dialog = GTK_FILE_DIALOG(source);
    GFile *file = gtk_file_dialog_save_finish(dialog, result, NULL);
    if (!file) return;

    char *path = g_file_get_path(file);
    g_object_unref(file);
    if (!path) return;

    TabInfo *tab = get_current_tab(app);
    if (!tab) { g_free(path); return; }

    g_free(tab->filepath);
    tab->filepath = path;
    update_tab_label(tab);

    /* set language from new filename */
    GtkSourceLanguageManager *lm = gtk_source_language_manager_get_default();
    GtkSourceLanguage *lang = gtk_source_language_manager_guess_language(lm, path, NULL);
    gtk_source_buffer_set_language(tab->buffer, lang);
    gtk_source_buffer_set_highlight_syntax(tab->buffer, lang != NULL);

    save_current_tab(app);
    update_statusbar(app);
}

void save_as_current_tab(EdApp *app)
{
    TabInfo *tab = get_current_tab(app);
    if (!tab) return;

    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Save As");

    if (tab->filepath) {
        GFile *gf = g_file_new_for_path(tab->filepath);
        gtk_file_dialog_set_initial_file(dialog, gf);
        g_object_unref(gf);
    }

    gtk_file_dialog_save(dialog, GTK_WINDOW(app->window), NULL,
                          on_save_as_finish, app);
    g_object_unref(dialog);
}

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
