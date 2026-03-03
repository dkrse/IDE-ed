#include "ed.h"

#define FILE_SIZE_WARN  (10 * 1024 * 1024)   /* 10 MB — disable highlighting */
#define FILE_SIZE_MAX   (50 * 1024 * 1024)   /* 50 MB — refuse to open */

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
    return get_tab(app, page);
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

static void on_tab_close_clicked(GtkButton *btn, gpointer data G_GNUC_UNUSED)
{
    EdApp *app = g_object_get_data(G_OBJECT(btn), "ed-app");
    GtkWidget *scrolled = g_object_get_data(G_OBJECT(btn), "ed-scrolled");

    int page = gtk_notebook_page_num(GTK_NOTEBOOK(app->notebook), scrolled);
    if (page < 0) return;

    TabInfo *tab = get_tab(app, page);
    if (!tab) return;

    g_free(tab->filepath);
    g_free(tab);
    gtk_notebook_remove_page(GTK_NOTEBOOK(app->notebook), page);
    g_ptr_array_remove_index(app->tabs, page);

    if (app->tabs->len == 0)
        add_new_tab(app, NULL);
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

    g_object_set_data(G_OBJECT(close_btn), "ed-app", app);
    g_object_set_data(G_OBJECT(close_btn), "ed-scrolled", tab->scrolled);
    g_signal_connect(close_btn, "clicked", G_CALLBACK(on_tab_close_clicked), NULL);

    gtk_notebook_append_page(GTK_NOTEBOOK(app->notebook),
                             tab->scrolled, tab->label_box);
    gtk_notebook_set_tab_reorderable(GTK_NOTEBOOK(app->notebook),
                                     tab->scrolled, TRUE);
    gtk_notebook_set_current_page(GTK_NOTEBOOK(app->notebook), index);
    return index;
}

void close_current_tab(EdApp *app)
{
    int page = gtk_notebook_get_current_page(GTK_NOTEBOOK(app->notebook));
    if (page < 0) return;

    TabInfo *tab = get_tab(app, page);
    if (!tab) return;

    g_free(tab->filepath);
    g_free(tab);
    gtk_notebook_remove_page(GTK_NOTEBOOK(app->notebook), page);
    g_ptr_array_remove_index(app->tabs, page);

    if (app->tabs->len == 0)
        add_new_tab(app, NULL);
}

/* ── Async file load completion ────────────────────────────────────── */

typedef struct {
    EdApp *app;
    int tab_index;
    GtkWidget *scrolled; /* to find tab by widget if index shifts */
    gboolean large_file; /* skip syntax highlighting */
} AsyncLoadCtx;

static void finish_load_into_tab(EdApp *app, GtkWidget *scrolled,
                                 char *contents, gsize len,
                                 gboolean large_file)
{
    /* find tab by scrolled widget (index may have shifted) */
    TabInfo *tab = NULL;
    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app->tabs, i);
        if (t->scrolled == scrolled) { tab = t; break; }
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

    update_statusbar(app);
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

    finish_load_into_tab(ctx->app, ctx->scrolled, contents, len, ctx->large_file);
    g_free(ctx);
}

void open_file_in_tab(EdApp *app, const char *filepath)
{
    /* check if already open */
    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app->tabs, i);
        if (t->filepath && strcmp(t->filepath, filepath) == 0) {
            gtk_notebook_set_current_page(GTK_NOTEBOOK(app->notebook), i);
            return;
        }
    }

    /* file size guard */
    struct stat st;
    if (stat(filepath, &st) == 0) {
        if (st.st_size > FILE_SIZE_MAX) {
            g_warning("File too large (%ld bytes): %s", (long)st.st_size, filepath);
            return;
        }
    }

    gboolean large_file = (stat(filepath, &st) == 0 && st.st_size > FILE_SIZE_WARN);

    /* create tab immediately with "Loading..." placeholder */
    int idx = add_new_tab(app, filepath);
    TabInfo *tab = get_tab(app, idx);
    g_signal_handlers_block_by_func(tab->buffer, on_buffer_changed, tab);
    gtk_text_buffer_set_text(GTK_TEXT_BUFFER(tab->buffer), "Loading…", -1);
    g_signal_handlers_unblock_by_func(tab->buffer, on_buffer_changed, tab);

    AsyncLoadCtx *ctx = g_new0(AsyncLoadCtx, 1);
    ctx->app = app;
    ctx->scrolled = tab->scrolled;
    ctx->large_file = large_file;

    GFile *gfile = g_file_new_for_path(filepath);
    g_file_load_contents_async(gfile, NULL, on_local_file_read_finish, ctx);
    g_object_unref(gfile);
}

/* ── Async remote file I/O ─────────────────────────────────────────── */

typedef struct {
    EdApp *app;
    GtkWidget *scrolled;
    char *filepath;
} AsyncRemoteCtx;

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

    finish_load_into_tab(ctx->app, ctx->scrolled, contents, strlen(contents), FALSE);
    g_free(ctx->filepath);
    g_free(ctx);
}

void open_remote_file_in_tab(EdApp *app, const char *filepath)
{
    /* check if already open */
    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app->tabs, i);
        if (t->filepath && strcmp(t->filepath, filepath) == 0) {
            gtk_notebook_set_current_page(GTK_NOTEBOOK(app->notebook), i);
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
    ctx->scrolled = tab->scrolled;
    ctx->filepath = g_strdup(filepath);

    char *remote_cmd = g_strdup_printf("cat '%s'", filepath);
    ssh_run_async(app, remote_cmd, on_remote_file_read_finish, ctx);
    g_free(remote_cmd);
}

/* ── Save ──────────────────────────────────────────────────────────── */

static void on_remote_save_finish(GObject *source, GAsyncResult *result,
                                  gpointer data G_GNUC_UNUSED)
{
    GSubprocess *proc = G_SUBPROCESS(source);
    GError *err = NULL;
    if (!g_subprocess_communicate_utf8_finish(proc, result, NULL, NULL, &err)) {
        g_warning("Remote save failed: %s", err->message);
        g_error_free(err);
    }
}

void save_current_tab(EdApp *app)
{
    TabInfo *tab = get_current_tab(app);
    if (!tab) return;

    if (!tab->filepath) {
        g_message("No filepath set");
        return;
    }

    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(GTK_TEXT_BUFFER(tab->buffer), &start, &end);
    char *text = gtk_text_buffer_get_text(GTK_TEXT_BUFFER(tab->buffer),
                                          &start, &end, FALSE);

    if (app->ssh_connected) {
        /* async save via GSubprocess */
        char *cmd_str = g_strdup_printf(
            "ssh -o ControlPath=%s -p %d %s@%s -- sh -c 'cat > '\"'\"'%s'\"'\"''",
            app->ssh_ctl_path, app->ssh_port, app->ssh_user, app->ssh_host,
            tab->filepath);

        GError *err = NULL;
        GSubprocess *proc = g_subprocess_new(
            G_SUBPROCESS_FLAGS_STDIN_PIPE,
            &err, "sh", "-c", cmd_str, NULL);
        g_free(cmd_str);

        if (proc) {
            g_subprocess_communicate_utf8_async(proc, text, NULL,
                                                 on_remote_save_finish, NULL);
            g_object_unref(proc);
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
        return;
    }
    GtkSourceLanguage *lang = gtk_source_buffer_get_language(tab->buffer);
    const char *name = lang ? gtk_source_language_get_name(lang) : "Plain Text";
    gtk_label_set_text(GTK_LABEL(app->lang_label), name);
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
