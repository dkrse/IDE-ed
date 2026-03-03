#include "ed.h"

/* ── Helpers ───────────────────────────────────────────────────────── */

TabInfo *get_tab(EdApp *app, int index)
{
    if (index < 0 || (guint)index >= app->tabs->len)
        return NULL;
    return &g_array_index(app->tabs, TabInfo, index);
}

TabInfo *get_current_tab(EdApp *app)
{
    int page = gtk_notebook_get_current_page(GTK_NOTEBOOK(app->notebook));
    return get_tab(app, page);
}

void update_tab_label(TabInfo *tab)
{
    const char *name = tab->filepath
        ? g_path_get_basename(tab->filepath)
        : "untitled";
    char buf[256];
    snprintf(buf, sizeof(buf), "%s%s", tab->modified ? "● " : "", name);
    gtk_label_set_text(GTK_LABEL(tab->label), buf);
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
    gtk_notebook_remove_page(GTK_NOTEBOOK(app->notebook), page);
    g_array_remove_index(app->tabs, page);

    if (app->tabs->len == 0)
        add_new_tab(app, NULL);
}

int add_new_tab(EdApp *app, const char *filepath)
{
    TabInfo tab = {0};
    tab.filepath = filepath ? g_strdup(filepath) : NULL;
    tab.modified = FALSE;

    tab.scrolled = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(tab.scrolled),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(tab.scrolled, TRUE);
    gtk_widget_set_hexpand(tab.scrolled, TRUE);

    tab.buffer = gtk_source_buffer_new(NULL);
    tab.view = GTK_SOURCE_VIEW(gtk_source_view_new_with_buffer(tab.buffer));
    gtk_source_view_set_show_line_numbers(tab.view, app->show_line_numbers);
    gtk_source_view_set_tab_width(tab.view, 4);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(tab.view), TRUE);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(tab.view), 8);
    gtk_text_view_set_right_margin(GTK_TEXT_VIEW(tab.view), 8);
    gtk_text_view_set_top_margin(GTK_TEXT_VIEW(tab.view), 6);
    gtk_text_view_set_bottom_margin(GTK_TEXT_VIEW(tab.view), 6);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(tab.view), GTK_WRAP_NONE);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(tab.scrolled),
                                  GTK_WIDGET(tab.view));

    /* tab label with close button */
    const char *basename = filepath ? g_path_get_basename(filepath) : "untitled";
    tab.label_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    tab.label = gtk_label_new(basename);
    gtk_widget_add_css_class(tab.label, "tab-label");
    gtk_box_append(GTK_BOX(tab.label_box), tab.label);

    GtkWidget *close_btn = gtk_button_new_from_icon_name("window-close-symbolic");
    gtk_widget_add_css_class(close_btn, "flat");
    gtk_widget_add_css_class(close_btn, "tab-close-btn");
    gtk_box_append(GTK_BOX(tab.label_box), close_btn);

    g_array_append_val(app->tabs, tab);
    int index = app->tabs->len - 1;

    TabInfo *stored = &g_array_index(app->tabs, TabInfo, index);
    g_signal_connect(stored->buffer, "changed",
                     G_CALLBACK(on_buffer_changed), stored);

    g_object_set_data(G_OBJECT(close_btn), "ed-app", app);
    g_object_set_data(G_OBJECT(close_btn), "ed-scrolled", tab.scrolled);
    g_signal_connect(close_btn, "clicked", G_CALLBACK(on_tab_close_clicked), NULL);

    gtk_notebook_append_page(GTK_NOTEBOOK(app->notebook),
                             tab.scrolled, tab.label_box);
    gtk_notebook_set_tab_reorderable(GTK_NOTEBOOK(app->notebook),
                                     tab.scrolled, TRUE);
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
    gtk_notebook_remove_page(GTK_NOTEBOOK(app->notebook), page);
    g_array_remove_index(app->tabs, page);

    if (app->tabs->len == 0)
        add_new_tab(app, NULL);
}

/* ── File I/O ──────────────────────────────────────────────────────── */

void open_file_in_tab(EdApp *app, const char *filepath)
{
    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = &g_array_index(app->tabs, TabInfo, i);
        if (t->filepath && strcmp(t->filepath, filepath) == 0) {
            gtk_notebook_set_current_page(GTK_NOTEBOOK(app->notebook), i);
            return;
        }
    }

    char *contents = NULL;
    gsize len = 0;
    GError *err = NULL;
    if (!g_file_get_contents(filepath, &contents, &len, &err)) {
        g_warning("Cannot open %s: %s", filepath, err->message);
        g_error_free(err);
        return;
    }

    if (!g_utf8_validate(contents, len, NULL)) {
        char *valid = g_utf8_make_valid(contents, len);
        g_free(contents);
        contents = valid;
    }

    int idx = add_new_tab(app, filepath);
    TabInfo *tab = get_tab(app, idx);
    gtk_text_buffer_set_text(GTK_TEXT_BUFFER(tab->buffer), contents, -1);
    tab->modified = FALSE;
    update_tab_label(tab);
    g_free(contents);
}

void open_remote_file_in_tab(EdApp *app, const char *filepath)
{
    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = &g_array_index(app->tabs, TabInfo, i);
        if (t->filepath && strcmp(t->filepath, filepath) == 0) {
            gtk_notebook_set_current_page(GTK_NOTEBOOK(app->notebook), i);
            return;
        }
    }

    char *remote_cmd = g_strdup_printf("cat '%s'", filepath);
    char *contents = ssh_run(app, remote_cmd);
    g_free(remote_cmd);

    if (!contents) {
        g_warning("Failed to read remote file: %s", filepath);
        return;
    }

    if (!g_utf8_validate(contents, -1, NULL)) {
        char *valid = g_utf8_make_valid(contents, -1);
        g_free(contents);
        contents = valid;
    }

    int idx = add_new_tab(app, filepath);
    TabInfo *tab = get_tab(app, idx);
    gtk_text_buffer_set_text(GTK_TEXT_BUFFER(tab->buffer), contents, -1);
    tab->modified = FALSE;
    update_tab_label(tab);
    g_free(contents);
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
        char *cmd = g_strdup_printf(
            "ssh -o ControlPath=%s -p %d %s@%s -- sh -c 'cat > '\"'\"'%s'\"'\"''",
            app->ssh_ctl_path, app->ssh_port, app->ssh_user, app->ssh_host,
            tab->filepath);
        FILE *pipe = popen(cmd, "w");
        if (pipe) {
            fwrite(text, 1, strlen(text), pipe);
            pclose(pipe);
        }
        g_free(cmd);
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

    /* apply line numbers to all open tabs */
    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = &g_array_index(app->tabs, TabInfo, i);
        gtk_source_view_set_show_line_numbers(t->view, app->show_line_numbers);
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
