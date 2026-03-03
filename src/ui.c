#include "ed.h"
#include <sys/inotify.h>

/* ── CSS — Zed One Dark inspired ───────────────────────────────────── */

void load_css(void)
{
    GtkCssProvider *css = gtk_css_provider_new();
    static const char *css_data =
        /* -- base window -- */
        "window {"
        "  background-color: #f5f5f5;"
        "  color: #333333;"
        "}"

        /* -- menubar -- */
        "menubar {"
        "  background-color: #f0f0f0;"
        "  color: #555555;"
        "  border-bottom: 1px solid #d0d0d0;"
        "}"
        "menubar > item {"
        "  color: #555555;"
        "  padding: 4px 8px;"
        "}"
        "menubar > item:hover {"
        "  background-color: #e0e0e0;"
        "  color: #333333;"
        "}"
        "popover {"
        "  background-color: #ffffff;"
        "  color: #333333;"
        "}"
        "popover > contents {"
        "  background-color: #ffffff;"
        "  color: #333333;"
        "  border: 1px solid #d0d0d0;"
        "  border-radius: 6px;"
        "}"
        "popover modelbutton {"
        "  color: #333333;"
        "}"
        "popover modelbutton:hover {"
        "  background-color: #e8e8e8;"
        "}"

        /* -- toolbar -- */
        ".toolbar {"
        "  background-color: #f0f0f0;"
        "  border-bottom: 1px solid #d0d0d0;"
        "}"
        ".toolbar button {"
        "  color: #666666;"
        "  padding: 4px 10px;"
        "  min-height: 0;"
        "  border-radius: 4px;"
        "}"
        ".toolbar button:hover {"
        "  color: #333333;"
        "  background-color: #e0e0e0;"
        "}"

        /* -- panel headers -- */
        ".panel-header {"
        "  background-color: #e8e8e8;"
        "  border-bottom: 1px solid #d0d0d0;"
        "  min-height: 32px;"
        "}"
        ".panel-header-label {"
        "  color: #666666;"
        "  font-size: 12px;"
        "  font-weight: 600;"
        "  text-transform: uppercase;"
        "  letter-spacing: 0.5px;"
        "}"

        /* -- file panel -- */
        ".file-panel {"
        "  background-color: #f5f5f5;"
        "  border-right: 1px solid #d0d0d0;"
        "}"

        /* -- file tree (GtkListView) -- */
        ".file-tree {"
        "  background-color: #f5f5f5;"
        "  color: #555555;"
        "  font-size: 13px;"
        "}"
        "listview.file-tree > row:selected {"
        "  background-color: #d8e4f0;"
        "  color: #333333;"
        "}"
        "listview.file-tree > row:hover {"
        "  background-color: #e8e8e8;"
        "}"

        /* -- editor notebook -- */
        ".editor-notebook header {"
        "  background-color: #f0f0f0;"
        "  border-bottom: 1px solid #d0d0d0;"
        "}"
        ".editor-notebook header tab {"
        "  background-color: #f0f0f0;"
        "  color: #666666;"
        "  padding: 4px 12px;"
        "  border: none;"
        "  border-bottom: 1px solid transparent;"
        "  min-height: 28px;"
        "}"
        ".editor-notebook header tab:checked {"
        "  background-color: #ffffff;"
        "  color: #333333;"
        "  border-bottom: 1px solid #999999;"
        "}"
        ".editor-notebook header tab:hover {"
        "  background-color: #e8e8e8;"
        "  color: #333333;"
        "}"

        /* -- tab close button -- */
        ".tab-close-btn {"
        "  padding: 0;"
        "  margin: 0;"
        "  min-width: 16px;"
        "  min-height: 16px;"
        "  opacity: 0.4;"
        "}"
        ".tab-close-btn:hover {"
        "  opacity: 1.0;"
        "}"
        ".tab-close-btn image {"
        "  -gtk-icon-size: 12px;"
        "}"
        ".editor-notebook stack {"
        "  background-color: #ffffff;"
        "}"

        /* -- text editor -- */
        "textview {"
        "  background-color: #ffffff;"
        "  color: #333333;"
        "  font-size: 15px;"
        "}"
        "textview text {"
        "  background-color: #ffffff;"
        "  color: #333333;"
        "  caret-color: #4a90d9;"
        "}"
        "textview text selection {"
        "  background-color: #b4d5fe;"
        "  color: #333333;"
        "}"

        /* -- line number gutter -- */
        "gutterrenderer {"
        "  background-color: #f0f0f0;"
        "  color: #999999;"
        "}"

        /* -- terminal panel -- */
        ".term-panel {"
        "  background-color: #f5f5f5;"
        "  border-top: 1px solid #d0d0d0;"
        "}"
        ".term-notebook header {"
        "  background-color: #f0f0f0;"
        "  border-bottom: 1px solid #d0d0d0;"
        "}"
        ".term-notebook header tab {"
        "  background-color: #f0f0f0;"
        "  color: #666666;"
        "  padding: 2px 10px;"
        "  border: none;"
        "  border-bottom: 1px solid transparent;"
        "  min-height: 24px;"
        "}"
        ".term-notebook header tab:checked {"
        "  background-color: #ffffff;"
        "  color: #333333;"
        "  border-bottom: 1px solid #999999;"
        "}"
        ".term-notebook header tab:hover {"
        "  background-color: #e8e8e8;"
        "  color: #333333;"
        "}"

        /* -- status bar -- */
        ".statusbar {"
        "  background-color: #e8e8e8;"
        "  border-top: 1px solid #d0d0d0;"
        "  min-height: 24px;"
        "  padding: 2px 12px;"
        "}"
        ".statusbar label {"
        "  font-size: 12px;"
        "  color: #666666;"
        "}"

        /* -- scrollbars -- */
        "scrollbar slider {"
        "  background-color: #c0c0c0;"
        "  border-radius: 4px;"
        "  min-width: 6px;"
        "  min-height: 6px;"
        "}"
        "scrollbar slider:hover {"
        "  background-color: #a0a0a0;"
        "}"
        "scrollbar {"
        "  background-color: transparent;"
        "}"

        /* -- paned separator -- */
        "paned > separator {"
        "  background-color: #d0d0d0;"
        "  min-width: 1px;"
        "  min-height: 1px;"
        "}"

        /* -- entries / inputs -- */
        "entry {"
        "  background-color: #ffffff;"
        "  color: #333333;"
        "  border: 1px solid #c0c0c0;"
        "  border-radius: 4px;"
        "  padding: 4px 8px;"
        "  min-height: 24px;"
        "}"
        "entry:focus-within {"
        "  border-color: #4a90d9;"
        "}"

        /* -- spin button -- */
        "spinbutton {"
        "  background-color: #ffffff;"
        "  color: #333333;"
        "  border: 1px solid #c0c0c0;"
        "  border-radius: 4px;"
        "}"
        "spinbutton text {"
        "  background-color: #ffffff;"
        "  color: #333333;"
        "}"
        ;

    gtk_css_provider_load_from_string(css, css_data);
    gtk_style_context_add_provider_for_display(
        gdk_display_get_default(),
        GTK_STYLE_PROVIDER(css),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);
}

/* ── UI helpers ────────────────────────────────────────────────────── */

GtkWidget *make_panel_header(const char *title, GtkWidget **out_label)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(box, "panel-header");
    gtk_widget_set_size_request(box, -1, 32);

    GtkWidget *lbl = gtk_label_new(title);
    gtk_widget_add_css_class(lbl, "panel-header-label");
    gtk_widget_set_halign(lbl, GTK_ALIGN_START);
    gtk_widget_set_margin_start(lbl, 12);
    gtk_box_append(GTK_BOX(box), lbl);

    if (out_label) *out_label = lbl;
    return box;
}

/* ── Toolbar callbacks ─────────────────────────────────────────────── */

static void on_toggle_files(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    EdApp *app = data;
    gboolean visible = gtk_widget_get_visible(app->file_panel);
    gtk_widget_set_visible(app->file_panel, !visible);
}

static void on_toggle_terminal(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    EdApp *app = data;
    gboolean visible = gtk_widget_get_visible(app->term_box);
    gtk_widget_set_visible(app->term_box, !visible);
}


void build_toolbar(EdApp *app G_GNUC_UNUSED, GtkWidget *box G_GNUC_UNUSED)
{
    /* toolbar removed — all actions are in the menubar */
}

static void on_notebook_switch_page(GtkNotebook *nb G_GNUC_UNUSED,
                                    GtkWidget *page G_GNUC_UNUSED,
                                    guint page_num G_GNUC_UNUSED,
                                    gpointer data)
{
    update_statusbar((EdApp *)data);
}

void build_editor(EdApp *app)
{
    app->notebook = gtk_notebook_new();
    gtk_notebook_set_scrollable(GTK_NOTEBOOK(app->notebook), TRUE);
    gtk_widget_set_vexpand(app->notebook, TRUE);
    gtk_widget_set_hexpand(app->notebook, TRUE);
    gtk_widget_add_css_class(app->notebook, "editor-notebook");

    g_signal_connect(app->notebook, "switch-page",
                     G_CALLBACK(on_notebook_switch_page), app);

    add_new_tab(app, NULL);
}

/* ── Key bindings ──────────────────────────────────────────────────── */

static gboolean on_key_pressed(GtkEventControllerKey *ctrl G_GNUC_UNUSED,
                               guint keyval,
                               guint keycode G_GNUC_UNUSED,
                               GdkModifierType state,
                               gpointer data)
{
    EdApp *app = data;

    if (!(state & GDK_CONTROL_MASK))
        return FALSE;

    switch (keyval) {
    case GDK_KEY_s:
        save_current_tab(app);
        return TRUE;
    case GDK_KEY_o:
        if (!app->ssh_connected)
            open_file_dialog(app);
        return TRUE;
    case GDK_KEY_w:
        close_current_tab(app);
        return TRUE;
    case GDK_KEY_t:
        add_new_tab(app, NULL);
        return TRUE;
    case GDK_KEY_1:
        on_toggle_files(NULL, app);
        return TRUE;
    case GDK_KEY_2:
        on_toggle_terminal(NULL, app);
        return TRUE;
    case GDK_KEY_plus:
    case GDK_KEY_equal:     /* Ctrl+= (unshifted +) */
        if (app->editor_font_size < 72) {
            app->editor_font_size++;
            apply_editor_settings(app);
        }
        return TRUE;
    case GDK_KEY_minus:
        if (app->editor_font_size > 6) {
            app->editor_font_size--;
            apply_editor_settings(app);
        }
        return TRUE;
    default:
        return FALSE;
    }
}

/* ── Settings dialog ───────────────────────────────────────────────── */

typedef struct {
    EdApp *app;
    GtkWidget *dialog;
    GtkWidget *editor_font_entry;
    GtkWidget *editor_size_spin;
    GtkWidget *browser_font_entry;
    GtkWidget *browser_size_spin;
    GtkWidget *terminal_font_entry;
    GtkWidget *terminal_size_spin;
    GtkWidget *line_numbers_check;
    GtkWidget *line_number_size_spin;
    GtkWidget *line_height_spin;
    GtkWidget *theme_dropdown;
    const char *const *scheme_ids;
} SettingsDialog;

static void on_settings_apply(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    SettingsDialog *sd = data;
    EdApp *app = sd->app;

    const PangoFontDescription *ed_desc = gtk_font_dialog_button_get_font_desc(
        GTK_FONT_DIALOG_BUTTON(sd->editor_font_entry));
    g_free(app->editor_font);
    app->editor_font = g_strdup(pango_font_description_get_family(ed_desc));
    app->editor_font_size = gtk_spin_button_get_value_as_int(
        GTK_SPIN_BUTTON(sd->editor_size_spin));

    const PangoFontDescription *br_desc = gtk_font_dialog_button_get_font_desc(
        GTK_FONT_DIALOG_BUTTON(sd->browser_font_entry));
    g_free(app->browser_font);
    app->browser_font = g_strdup(pango_font_description_get_family(br_desc));
    app->browser_font_size = gtk_spin_button_get_value_as_int(
        GTK_SPIN_BUTTON(sd->browser_size_spin));

    const PangoFontDescription *tm_desc = gtk_font_dialog_button_get_font_desc(
        GTK_FONT_DIALOG_BUTTON(sd->terminal_font_entry));
    g_free(app->terminal_font);
    app->terminal_font = g_strdup(pango_font_description_get_family(tm_desc));
    app->terminal_font_size = gtk_spin_button_get_value_as_int(
        GTK_SPIN_BUTTON(sd->terminal_size_spin));

    app->show_line_numbers = gtk_check_button_get_active(
        GTK_CHECK_BUTTON(sd->line_numbers_check));
    app->line_number_font_size = gtk_spin_button_get_value_as_int(
        GTK_SPIN_BUTTON(sd->line_number_size_spin));
    app->line_height = gtk_spin_button_get_value(
        GTK_SPIN_BUTTON(sd->line_height_spin));

    guint sel = gtk_drop_down_get_selected(GTK_DROP_DOWN(sd->theme_dropdown));
    if (sd->scheme_ids && sd->scheme_ids[sel]) {
        g_free(app->style_scheme);
        app->style_scheme = g_strdup(sd->scheme_ids[sel]);
    }

    apply_editor_settings(app);
    apply_style_scheme(app);
    apply_browser_font(app);
    apply_terminal_font(app);

    gtk_window_destroy(GTK_WINDOW(sd->dialog));
    g_free(sd);
}

static void on_settings_cancel(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    SettingsDialog *sd = data;
    gtk_window_destroy(GTK_WINDOW(sd->dialog));
    g_free(sd);
}

static GtkWidget *make_font_row(GtkGrid *grid, int row, const char *label_text,
                                const char *font_val, int size_val,
                                GtkWidget **out_font, GtkWidget **out_size)
{
    GtkWidget *lbl = gtk_label_new(label_text);
    gtk_widget_set_halign(lbl, GTK_ALIGN_END);
    gtk_widget_add_css_class(lbl, "dim-label");
    gtk_grid_attach(grid, lbl, 0, row, 1, 1);

    /* font chooser button (GtkFontDialogButton, GTK 4.14+) */
    GtkFontDialog *fd = gtk_font_dialog_new();
    GtkWidget *font_btn = gtk_font_dialog_button_new(fd);
    PangoFontDescription *desc = pango_font_description_from_string(font_val);
    pango_font_description_set_size(desc, size_val * PANGO_SCALE);
    gtk_font_dialog_button_set_font_desc(
        GTK_FONT_DIALOG_BUTTON(font_btn), desc);
    pango_font_description_free(desc);
    gtk_widget_set_hexpand(font_btn, TRUE);
    gtk_grid_attach(grid, font_btn, 1, row, 1, 1);

    GtkWidget *size_spin = gtk_spin_button_new_with_range(6, 72, 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(size_spin), size_val);
    gtk_grid_attach(grid, size_spin, 2, row, 1, 1);

    *out_font = font_btn;
    *out_size = size_spin;
    return lbl;
}

void show_settings_dialog(EdApp *app)
{
    GtkWidget *dialog = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(dialog), "Settings");
    gtk_window_set_transient_for(GTK_WINDOW(dialog), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dialog), 440, -1);
    gtk_window_set_resizable(GTK_WINDOW(dialog), FALSE);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_start(vbox, 16);
    gtk_widget_set_margin_end(vbox, 16);
    gtk_widget_set_margin_top(vbox, 16);
    gtk_widget_set_margin_bottom(vbox, 16);

    /* column headers */
    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 12);

    GtkWidget *hdr_font = gtk_label_new("Font");
    GtkWidget *hdr_size = gtk_label_new("Size");
    gtk_widget_add_css_class(hdr_font, "dim-label");
    gtk_widget_add_css_class(hdr_size, "dim-label");
    gtk_grid_attach(GTK_GRID(grid), hdr_font, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), hdr_size, 2, 0, 1, 1);

    SettingsDialog *sd = g_new0(SettingsDialog, 1);
    sd->app = app;
    sd->dialog = dialog;

    make_font_row(GTK_GRID(grid), 1, "Editor",
                  app->editor_font, app->editor_font_size,
                  &sd->editor_font_entry, &sd->editor_size_spin);
    make_font_row(GTK_GRID(grid), 2, "File Browser",
                  app->browser_font, app->browser_font_size,
                  &sd->browser_font_entry, &sd->browser_size_spin);
    make_font_row(GTK_GRID(grid), 3, "Terminal",
                  app->terminal_font, app->terminal_font_size,
                  &sd->terminal_font_entry, &sd->terminal_size_spin);

    gtk_box_append(GTK_BOX(vbox), grid);

    /* line numbers */
    GtkWidget *ln_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    sd->line_numbers_check = gtk_check_button_new_with_label("Show line numbers");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(sd->line_numbers_check),
                                app->show_line_numbers);
    gtk_box_append(GTK_BOX(ln_box), sd->line_numbers_check);

    GtkWidget *ln_size_lbl = gtk_label_new("Size");
    gtk_widget_add_css_class(ln_size_lbl, "dim-label");
    gtk_box_append(GTK_BOX(ln_box), ln_size_lbl);
    sd->line_number_size_spin = gtk_spin_button_new_with_range(6, 72, 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(sd->line_number_size_spin),
                              app->line_number_font_size);
    gtk_box_append(GTK_BOX(ln_box), sd->line_number_size_spin);

    GtkWidget *lh_lbl = gtk_label_new("Line height");
    gtk_widget_add_css_class(lh_lbl, "dim-label");
    gtk_box_append(GTK_BOX(ln_box), lh_lbl);
    sd->line_height_spin = gtk_spin_button_new_with_range(0.8, 3.0, 0.1);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(sd->line_height_spin), 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(sd->line_height_spin),
                              app->line_height);
    gtk_box_append(GTK_BOX(ln_box), sd->line_height_spin);
    gtk_box_append(GTK_BOX(vbox), ln_box);

    /* theme dropdown */
    GtkWidget *theme_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *theme_lbl = gtk_label_new("Theme");
    gtk_widget_add_css_class(theme_lbl, "dim-label");
    gtk_box_append(GTK_BOX(theme_box), theme_lbl);

    GtkSourceStyleSchemeManager *sm = gtk_source_style_scheme_manager_get_default();
    sd->scheme_ids = gtk_source_style_scheme_manager_get_scheme_ids(sm);
    guint n_schemes = 0;
    guint active_idx = 0;
    for (const char *const *p = sd->scheme_ids; p && *p; p++) {
        if (g_strcmp0(*p, app->style_scheme) == 0)
            active_idx = n_schemes;
        n_schemes++;
    }
    /* build display names */
    const char **names = g_new0(const char *, n_schemes + 1);
    for (guint i = 0; i < n_schemes; i++) {
        GtkSourceStyleScheme *s = gtk_source_style_scheme_manager_get_scheme(sm, sd->scheme_ids[i]);
        names[i] = gtk_source_style_scheme_get_name(s);
    }
    sd->theme_dropdown = gtk_drop_down_new_from_strings(names);
    g_free(names);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(sd->theme_dropdown), active_idx);
    gtk_widget_set_hexpand(sd->theme_dropdown, TRUE);
    gtk_box_append(GTK_BOX(theme_box), sd->theme_dropdown);
    gtk_box_append(GTK_BOX(vbox), theme_box);

    /* buttons */
    GtkWidget *btn_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(btn_box, GTK_ALIGN_END);

    GtkWidget *btn_cancel = gtk_button_new_with_label("Cancel");
    GtkWidget *btn_apply = gtk_button_new_with_label("Apply");
    gtk_widget_add_css_class(btn_apply, "suggested-action");

    gtk_box_append(GTK_BOX(btn_box), btn_cancel);
    gtk_box_append(GTK_BOX(btn_box), btn_apply);
    gtk_box_append(GTK_BOX(vbox), btn_box);

    g_signal_connect(btn_apply, "clicked",
                     G_CALLBACK(on_settings_apply), sd);
    g_signal_connect(btn_cancel, "clicked",
                     G_CALLBACK(on_settings_cancel), sd);

    gtk_window_set_child(GTK_WINDOW(dialog), vbox);
    gtk_window_present(GTK_WINDOW(dialog));
}

/* ── Menu actions ──────────────────────────────────────────────────── */

static void on_action_new_file(GSimpleAction *action G_GNUC_UNUSED,
                               GVariant *param G_GNUC_UNUSED, gpointer data)
{
    add_new_tab((EdApp *)data, NULL);
}

static void on_action_open_file(GSimpleAction *action G_GNUC_UNUSED,
                                GVariant *param G_GNUC_UNUSED, gpointer data)
{
    EdApp *app = data;
    if (!app->ssh_connected)
        open_file_dialog(app);
}

static void on_action_open_dir_finish(GObject *source, GAsyncResult *result,
                                      gpointer data)
{
    EdApp *app = data;
    GtkFileDialog *dialog = GTK_FILE_DIALOG(source);
    GFile *folder = gtk_file_dialog_select_folder_finish(dialog, result, NULL);
    if (folder) {
        char *path = g_file_get_path(folder);
        if (path) {
            if (chdir(path) == 0) {
                refresh_file_browser(app);
                /* sync terminal to new directory */
                char *cmd = g_strdup_printf("cd '%s'\n", path);
                VteTerminal *cterm = get_current_terminal(app);
                if (cterm)
                    vte_terminal_feed_child(cterm, cmd, -1);
                g_free(cmd);
            }
            g_free(path);
        }
        g_object_unref(folder);
    }
}

static void on_action_open_dir(GSimpleAction *action G_GNUC_UNUSED,
                               GVariant *param G_GNUC_UNUSED, gpointer data)
{
    EdApp *app = data;
    if (app->ssh_connected) return;

    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Open Directory");
    gtk_file_dialog_select_folder(dialog, GTK_WINDOW(app->window), NULL,
                                  on_action_open_dir_finish, app);
    g_object_unref(dialog);
}

static void on_action_save(GSimpleAction *action G_GNUC_UNUSED,
                           GVariant *param G_GNUC_UNUSED, gpointer data)
{
    save_current_tab((EdApp *)data);
}

static void on_action_close_tab(GSimpleAction *action G_GNUC_UNUSED,
                                GVariant *param G_GNUC_UNUSED, gpointer data)
{
    close_current_tab((EdApp *)data);
}

static void on_action_settings(GSimpleAction *action G_GNUC_UNUSED,
                               GVariant *param G_GNUC_UNUSED, gpointer data)
{
    show_settings_dialog((EdApp *)data);
}

static void on_action_toggle_files(GSimpleAction *action G_GNUC_UNUSED,
                                   GVariant *param G_GNUC_UNUSED, gpointer data)
{
    on_toggle_files(NULL, data);
}

static void on_action_toggle_terminal(GSimpleAction *action G_GNUC_UNUSED,
                                      GVariant *param G_GNUC_UNUSED, gpointer data)
{
    on_toggle_terminal(NULL, data);
}

static void on_action_ssh_connect(GSimpleAction *action G_GNUC_UNUSED,
                                  GVariant *param G_GNUC_UNUSED, gpointer data)
{
    show_ssh_dialog((EdApp *)data);
}

static void on_action_ssh_disconnect(GSimpleAction *action G_GNUC_UNUSED,
                                     GVariant *param G_GNUC_UNUSED, gpointer data)
{
    EdApp *app = data;
    if (!app->ssh_connected) return;

    ssh_stop_master(app);
    app->ssh_connected = FALSE;
    g_free(app->ssh_host); app->ssh_host = NULL;
    g_free(app->ssh_user); app->ssh_user = NULL;

    VteTerminal *term = get_current_terminal(app);
    if (term) {
        vte_terminal_reset(term, TRUE, TRUE);
        spawn_local_shell_in(app, term);
    }
    refresh_file_browser(app);
}

static const GActionEntry app_actions[] = {
    { "new-file",        on_action_new_file,        NULL, NULL, NULL, {0} },
    { "open-file",       on_action_open_file,       NULL, NULL, NULL, {0} },
    { "open-dir",        on_action_open_dir,        NULL, NULL, NULL, {0} },
    { "save",            on_action_save,            NULL, NULL, NULL, {0} },
    { "close-tab",       on_action_close_tab,       NULL, NULL, NULL, {0} },
    { "settings",        on_action_settings,        NULL, NULL, NULL, {0} },
    { "toggle-files",    on_action_toggle_files,    NULL, NULL, NULL, {0} },
    { "toggle-terminal", on_action_toggle_terminal, NULL, NULL, NULL, {0} },
    { "ssh-connect",     on_action_ssh_connect,     NULL, NULL, NULL, {0} },
    { "ssh-disconnect",  on_action_ssh_disconnect,  NULL, NULL, NULL, {0} },
};

static GMenuModel *build_menubar(void)
{
    GMenu *file_menu = g_menu_new();
    g_menu_append(file_menu, "New File",        "app.new-file");
    g_menu_append(file_menu, "Open File…",      "app.open-file");
    g_menu_append(file_menu, "Open Directory…", "app.open-dir");
    g_menu_append(file_menu, "Save",            "app.save");
    g_menu_append(file_menu, "Close Tab",       "app.close-tab");

    GMenu *edit_menu = g_menu_new();
    g_menu_append(edit_menu, "Settings…",       "app.settings");

    GMenu *view_menu = g_menu_new();
    g_menu_append(view_menu, "File Browser",    "app.toggle-files");
    g_menu_append(view_menu, "Terminal",         "app.toggle-terminal");

    GMenu *ssh_menu = g_menu_new();
    g_menu_append(ssh_menu, "Connect…",         "app.ssh-connect");
    g_menu_append(ssh_menu, "Disconnect",        "app.ssh-disconnect");

    GMenu *menubar = g_menu_new();
    g_menu_append_submenu(menubar, "File", G_MENU_MODEL(file_menu));
    g_menu_append_submenu(menubar, "Edit", G_MENU_MODEL(edit_menu));
    g_menu_append_submenu(menubar, "View", G_MENU_MODEL(view_menu));
    g_menu_append_submenu(menubar, "SSH",  G_MENU_MODEL(ssh_menu));
    g_object_unref(file_menu);
    g_object_unref(edit_menu);
    g_object_unref(view_menu);
    g_object_unref(ssh_menu);

    return G_MENU_MODEL(menubar);
}

/* ── Activate ──────────────────────────────────────────────────────── */

static void activate(GtkApplication *gtkapp, gpointer data)
{
    EdApp *app = data;
    app->app = gtkapp;

    load_css();

    /* actions & menubar */
    g_action_map_add_action_entries(G_ACTION_MAP(gtkapp), app_actions,
                                    G_N_ELEMENTS(app_actions), app);
    gtk_application_set_menubar(gtkapp, build_menubar());

    app->window = gtk_application_window_new(gtkapp);
    gtk_application_window_set_show_menubar(
        GTK_APPLICATION_WINDOW(app->window), TRUE);
    gtk_window_set_title(GTK_WINDOW(app->window), "ed");
    gtk_window_set_default_size(GTK_WINDOW(app->window), 1200, 800);

    /* key controller — capture phase */
    GtkEventController *key_ctrl = gtk_event_controller_key_new();
    g_signal_connect(key_ctrl, "key-pressed",
                     G_CALLBACK(on_key_pressed), app);
    gtk_widget_add_controller(app->window, key_ctrl);
    gtk_event_controller_set_propagation_phase(key_ctrl, GTK_PHASE_CAPTURE);

    /* main layout: vbox → toolbar + paned */
    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_window_set_child(GTK_WINDOW(app->window), vbox);

    build_toolbar(app, vbox);
    build_file_browser(app);
    build_editor(app);
    apply_style_scheme(app);
    build_terminal(app);

    /* inner paned: editor (top) | terminal (bottom) */
    app->inner_paned = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
    gtk_paned_set_start_child(GTK_PANED(app->inner_paned), app->notebook);
    gtk_paned_set_end_child(GTK_PANED(app->inner_paned), app->term_box);
    gtk_paned_set_resize_start_child(GTK_PANED(app->inner_paned), TRUE);
    gtk_paned_set_resize_end_child(GTK_PANED(app->inner_paned), FALSE);
    gtk_paned_set_shrink_start_child(GTK_PANED(app->inner_paned), FALSE);
    gtk_paned_set_shrink_end_child(GTK_PANED(app->inner_paned), FALSE);

    /* outer paned: file browser (left) | inner paned (right) */
    app->outer_paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_paned_set_start_child(GTK_PANED(app->outer_paned), app->file_panel);
    gtk_paned_set_end_child(GTK_PANED(app->outer_paned), app->inner_paned);
    gtk_paned_set_resize_start_child(GTK_PANED(app->outer_paned), FALSE);
    gtk_paned_set_resize_end_child(GTK_PANED(app->outer_paned), TRUE);
    gtk_paned_set_shrink_start_child(GTK_PANED(app->outer_paned), FALSE);
    gtk_paned_set_shrink_end_child(GTK_PANED(app->outer_paned), FALSE);
    gtk_paned_set_position(GTK_PANED(app->outer_paned), 240);

    gtk_widget_set_vexpand(app->outer_paned, TRUE);
    gtk_box_append(GTK_BOX(vbox), app->outer_paned);

    /* status bar */
    app->statusbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(app->statusbar, "statusbar");
    app->lang_label = gtk_label_new("Plain Text");
    gtk_widget_set_halign(app->lang_label, GTK_ALIGN_END);
    gtk_widget_set_hexpand(app->lang_label, TRUE);
    gtk_box_append(GTK_BOX(app->statusbar), app->lang_label);
    gtk_box_append(GTK_BOX(vbox), app->statusbar);

    update_statusbar(app);
    gtk_window_present(GTK_WINDOW(app->window));
}

/* ── Main ──────────────────────────────────────────────────────────── */

int main(int argc, char *argv[])
{
    EdApp app = {0};
    app.tabs = g_ptr_array_new();
    app.ssh_port = 22;
    app.editor_font = g_strdup("Monospace");
    app.editor_font_size = 15;
    app.browser_font = g_strdup("Sans");
    app.browser_font_size = 13;
    app.terminal_font = g_strdup("Monospace");
    app.terminal_font_size = 11;
    app.show_line_numbers = TRUE;
    app.line_number_font_size = 11;
    app.line_height = 1.2;
    app.style_scheme = g_strdup("classic");

    GtkApplication *gtkapp = gtk_application_new("com.ed.ide",
                                                  G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(gtkapp, "activate", G_CALLBACK(activate), &app);

    int status = g_application_run(G_APPLICATION(gtkapp), argc, argv);

    if (app.ssh_connected)
        ssh_stop_master(&app);

    for (guint i = 0; i < app.tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app.tabs, i);
        g_free(t->filepath);
        g_free(t);
    }
    g_ptr_array_free(app.tabs, TRUE);
    g_free(app.ssh_host);
    g_free(app.ssh_user);
    g_free(app.ssh_ctl_path);
    g_free(app.ssh_askpass_path);
    if (app.dir_debounce_id)
        g_source_remove(app.dir_debounce_id);
    if (app.inotify_source_id)
        g_source_remove(app.inotify_source_id);
    if (app.inotify_wd >= 0 && app.inotify_fd >= 0)
        inotify_rm_watch(app.inotify_fd, app.inotify_wd);
    if (app.inotify_fd >= 0)
        close(app.inotify_fd);
    g_free(app.editor_font);
    g_free(app.browser_font);
    g_free(app.terminal_font);
    g_free(app.style_scheme);
    g_object_unref(gtkapp);

    return status;
}
