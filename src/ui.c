#include "ed.h"
#include <sys/inotify.h>

static void save_settings(EdApp *app);
static void load_settings(EdApp *app);

/* ── CSS ───────────────────────────────────────────────────────────── */

/* shared structural rules (no colours) */
#define CSS_STRUCTURAL \
    "menubar > item { padding: 4px 8px; }" \
    "popover > contents { border-radius: 6px; }" \
    ".toolbar button { padding: 4px 10px; min-height: 0; border-radius: 4px; }" \
    ".panel-header { min-height: 32px; }" \
    ".panel-header-label { font-size: 12px; font-weight: 600; " \
    "  text-transform: uppercase; letter-spacing: 0.5px; }" \
    ".file-tree { font-size: 13px; }" \
    ".global-search-results row { padding: 2px 8px; }" \
    ".editor-notebook header tab { padding: 4px 12px; border: none; " \
    "  border-bottom: 1px solid transparent; min-height: 28px; }" \
    ".tab-close-btn { padding: 0; margin: 0; min-width: 16px; " \
    "  min-height: 16px; opacity: 0.4; }" \
    ".tab-close-btn:hover { opacity: 1.0; }" \
    ".tab-close-btn image { -gtk-icon-size: 12px; }" \
    "textview { font-size: 15px; }" \
    ".term-notebook header tab { padding: 2px 10px; border: none; " \
    "  border-bottom: 1px solid transparent; min-height: 24px; }" \
    ".statusbar { min-height: 24px; padding: 2px 12px; }" \
    ".statusbar label { font-size: 12px; }" \
    "scrollbar slider { border-radius: 4px; min-width: 6px; min-height: 6px; }" \
    "scrollbar { background-color: transparent; }" \
    "paned > separator { min-width: 1px; min-height: 1px; }" \
    "entry { border-radius: 4px; padding: 4px 8px; min-height: 24px; }" \
    "spinbutton { border-radius: 4px; }" \
    ".search-bar { padding: 4px 8px; }" \
    ".search-bar entry { min-width: 260px; }" \
    ".search-bar label { font-size: 12px; margin-left: 8px; margin-right: 4px; }" \
    ".search-bar button { padding: 2px 6px; min-height: 0; }" \
    ".git-modified  { color: #c18401; }" \
    ".git-untracked { color: #50a14f; }" \
    ".git-added     { color: #50a14f; }" \
    ".git-deleted   { color: #e45649; }"

/* light theme colours */
#define CSS_LIGHT \
    "window { background-color: #f5f5f5; color: #333; }" \
    "menubar { background-color: #f0f0f0; color: #555; border-bottom: 1px solid #d0d0d0; }" \
    "menubar > item { color: #555; }" \
    "menubar > item:hover { background-color: #e0e0e0; color: #333; }" \
    "popover { background-color: #fff; color: #333; }" \
    "popover > contents { background-color: #fff; color: #333; border: 1px solid #d0d0d0; }" \
    "popover modelbutton { color: #333; }" \
    "popover modelbutton:hover { background-color: #e8e8e8; }" \
    ".toolbar { background-color: #f0f0f0; border-bottom: 1px solid #d0d0d0; }" \
    ".toolbar button { color: #666; }" \
    ".toolbar button:hover { color: #333; background-color: #e0e0e0; }" \
    ".panel-header { background-color: #e8e8e8; border-bottom: 1px solid #d0d0d0; }" \
    ".panel-header-label { color: #666; }" \
    ".file-panel { background-color: #f5f5f5; border-right: 1px solid #d0d0d0; }" \
    ".file-tree { background-color: #f5f5f5; color: #555; }" \
    "listview.file-tree > row:selected { background-color: #d8e4f0; color: #333; }" \
    "listview.file-tree > row:hover { background-color: #e8e8e8; }" \
    ".global-search-panel { border-top: 1px solid #d0d0d0; background-color: #f5f5f5; }" \
    ".global-search-results row:selected { background-color: #d8e4f0; }" \
    ".editor-notebook header { background-color: #f0f0f0; border-bottom: 1px solid #d0d0d0; }" \
    ".editor-notebook header tab { background-color: #f0f0f0; color: #666; }" \
    ".editor-notebook header tab:checked { background-color: #fff; color: #333; border-bottom: 1px solid #999; }" \
    ".editor-notebook header tab:hover { background-color: #e8e8e8; color: #333; }" \
    ".editor-notebook stack { background-color: #fff; }" \
    "textview { background-color: #fff; color: #333; }" \
    "textview text { background-color: #fff; color: #333; caret-color: #4a90d9; }" \
    "textview text selection { background-color: #b4d5fe; color: #333; }" \
    "gutterrenderer { background-color: #f0f0f0; color: #999; }" \
    ".term-panel { background-color: #f5f5f5; border-top: 1px solid #d0d0d0; }" \
    ".term-notebook header { background-color: #f0f0f0; border-bottom: 1px solid #d0d0d0; }" \
    ".term-notebook header tab { background-color: #f0f0f0; color: #666; }" \
    ".term-notebook header tab:checked { background-color: #fff; color: #333; border-bottom: 1px solid #999; }" \
    ".term-notebook header tab:hover { background-color: #e8e8e8; color: #333; }" \
    ".statusbar { background-color: #e8e8e8; border-top: 1px solid #d0d0d0; }" \
    ".statusbar label { color: #666; }" \
    "scrollbar slider { background-color: #c0c0c0; }" \
    "scrollbar slider:hover { background-color: #a0a0a0; }" \
    "paned > separator { background-color: #d0d0d0; }" \
    "entry { background-color: #fff; color: #333; border: 1px solid #c0c0c0; }" \
    "entry:focus-within { border-color: #4a90d9; }" \
    "spinbutton { background-color: #fff; color: #333; border: 1px solid #c0c0c0; }" \
    "spinbutton text { background-color: #fff; color: #333; }" \
    ".search-bar { background-color: #f0f0f0; border-bottom: 1px solid #d0d0d0; }" \
    ".search-bar label { color: #666; }"

/* dark theme colours */
#define CSS_DARK \
    "window { background-color: #21252b; color: #abb2bf; }" \
    "menubar { background-color: #282c34; color: #9da5b4; border-bottom: 1px solid #181a1f; }" \
    "menubar > item { color: #9da5b4; }" \
    "menubar > item:hover { background-color: #2c313a; color: #abb2bf; }" \
    "popover { background-color: #282c34; color: #abb2bf; }" \
    "popover > contents { background-color: #282c34; color: #abb2bf; border: 1px solid #181a1f; }" \
    "popover modelbutton { color: #abb2bf; }" \
    "popover modelbutton:hover { background-color: #2c313a; }" \
    ".toolbar { background-color: #282c34; border-bottom: 1px solid #181a1f; }" \
    ".toolbar button { color: #9da5b4; }" \
    ".toolbar button:hover { color: #abb2bf; background-color: #2c313a; }" \
    ".panel-header { background-color: #282c34; border-bottom: 1px solid #181a1f; }" \
    ".panel-header-label { color: #9da5b4; }" \
    ".file-panel { background-color: #21252b; border-right: 1px solid #181a1f; }" \
    ".file-tree { background-color: #21252b; color: #9da5b4; }" \
    "listview.file-tree > row:selected { background-color: #2c313a; color: #abb2bf; }" \
    "listview.file-tree > row:hover { background-color: #2c313a; }" \
    ".global-search-panel { border-top: 1px solid #181a1f; background-color: #21252b; }" \
    ".global-search-results row:selected { background-color: #2c313a; }" \
    ".editor-notebook header { background-color: #21252b; border-bottom: 1px solid #181a1f; }" \
    ".editor-notebook header tab { background-color: #21252b; color: #636d83; }" \
    ".editor-notebook header tab:checked { background-color: #282c34; color: #abb2bf; border-bottom: 1px solid #528bff; }" \
    ".editor-notebook header tab:hover { background-color: #2c313a; color: #abb2bf; }" \
    ".editor-notebook stack { background-color: #282c34; }" \
    "textview { background-color: #282c34; color: #abb2bf; }" \
    "textview text { background-color: #282c34; color: #abb2bf; caret-color: #528bff; }" \
    "textview text selection { background-color: #3e4451; color: #abb2bf; }" \
    "gutterrenderer { background-color: #282c34; color: #636d83; }" \
    ".term-panel { background-color: #21252b; border-top: 1px solid #181a1f; }" \
    ".term-notebook header { background-color: #21252b; border-bottom: 1px solid #181a1f; }" \
    ".term-notebook header tab { background-color: #21252b; color: #636d83; }" \
    ".term-notebook header tab:checked { background-color: #282c34; color: #abb2bf; border-bottom: 1px solid #528bff; }" \
    ".term-notebook header tab:hover { background-color: #2c313a; color: #abb2bf; }" \
    ".statusbar { background-color: #21252b; border-top: 1px solid #181a1f; }" \
    ".statusbar label { color: #636d83; }" \
    "scrollbar slider { background-color: #3e4451; }" \
    "scrollbar slider:hover { background-color: #4b5263; }" \
    "paned > separator { background-color: #181a1f; }" \
    "entry { background-color: #1b1d23; color: #abb2bf; border: 1px solid #181a1f; }" \
    "entry:focus-within { border-color: #528bff; }" \
    "spinbutton { background-color: #1b1d23; color: #abb2bf; border: 1px solid #181a1f; }" \
    "spinbutton text { background-color: #1b1d23; color: #abb2bf; }" \
    ".search-bar { background-color: #21252b; border-bottom: 1px solid #181a1f; }" \
    ".search-bar label { color: #636d83; }"

static GtkCssProvider *g_theme_css;

void load_css(gboolean dark)
{
    if (!g_theme_css) {
        g_theme_css = gtk_css_provider_new();
        gtk_style_context_add_provider_for_display(
            gdk_display_get_default(),
            GTK_STYLE_PROVIDER(g_theme_css),
            GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }
    char *css_data = g_strconcat(CSS_STRUCTURAL,
                                  dark ? CSS_DARK : CSS_LIGHT, NULL);
    gtk_css_provider_load_from_string(g_theme_css, css_data);
    g_free(css_data);
}

void reload_theme(EdApp *app)
{
    load_css(app->dark_mode);
    /* switch source view scheme */
    if (app->dark_mode) {
        g_free(app->style_scheme);
        app->style_scheme = g_strdup("Adwaita-dark");
    }
    apply_style_scheme(app);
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
    EdApp *app = data;
    update_statusbar(app);

    /* sync search context for the new tab */
    if (app->search_settings &&
        gtk_source_search_settings_get_search_text(app->search_settings)) {
        TabInfo *tab = get_tab(app, (int)page_num);
        if (tab)
            ensure_search_context(app, tab);
    }
}

static void on_search_entry_changed(GtkEditable *entry G_GNUC_UNUSED,
                                     gpointer data)
{
    EdApp *app = data;
    const char *text = gtk_editable_get_text(GTK_EDITABLE(app->search_entry));
    gtk_source_search_settings_set_search_text(app->search_settings,
                                                (text && *text) ? text : NULL);
    /* ensure all tabs have search contexts */
    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app->tabs, i);
        ensure_search_context(app, t);
    }
}

static gboolean on_search_entry_key(GtkEventControllerKey *ctrl G_GNUC_UNUSED,
                                     guint keyval,
                                     guint keycode G_GNUC_UNUSED,
                                     GdkModifierType state,
                                     gpointer data)
{
    EdApp *app = data;
    if (keyval == GDK_KEY_Escape) {
        hide_search_bar(app);
        return TRUE;
    }
    if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter) {
        if (state & GDK_SHIFT_MASK)
            search_prev(app);
        else
            search_next(app);
        return TRUE;
    }
    return FALSE;
}

static void on_search_prev_clicked(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    search_prev((EdApp *)data);
}

static void on_search_next_clicked(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    search_next((EdApp *)data);
}

static void on_search_close_clicked(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    hide_search_bar((EdApp *)data);
}

static void on_replace_clicked(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    search_replace_one((EdApp *)data);
}

static void on_replace_all_clicked(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    search_replace_all((EdApp *)data);
}

static void on_gs_close_clicked(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    EdApp *app = data;
    gtk_revealer_set_reveal_child(
        GTK_REVEALER(app->global_search_revealer), FALSE);
}

static gboolean on_global_search_key(GtkEventControllerKey *ctrl G_GNUC_UNUSED,
                                      guint keyval,
                                      guint keycode G_GNUC_UNUSED,
                                      GdkModifierType state G_GNUC_UNUSED,
                                      gpointer data)
{
    EdApp *app = data;
    if (keyval == GDK_KEY_Escape) {
        gtk_revealer_set_reveal_child(
            GTK_REVEALER(app->global_search_revealer), FALSE);
        return TRUE;
    }
    return FALSE;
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

    /* search settings (shared across all tabs) */
    app->search_settings = gtk_source_search_settings_new();
    gtk_source_search_settings_set_wrap_around(app->search_settings, TRUE);
    gtk_source_search_settings_set_case_sensitive(app->search_settings, FALSE);

    /* search bar */
    GtkWidget *search_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_add_css_class(search_box, "search-bar");

    app->search_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(app->search_entry), "Find…");
    gtk_box_append(GTK_BOX(search_box), app->search_entry);

    app->search_count_label = gtk_label_new("");
    gtk_box_append(GTK_BOX(search_box), app->search_count_label);

    GtkWidget *prev_btn = gtk_button_new_from_icon_name("go-up-symbolic");
    gtk_widget_add_css_class(prev_btn, "flat");
    gtk_widget_set_tooltip_text(prev_btn, "Previous (Shift+Enter)");
    g_signal_connect(prev_btn, "clicked", G_CALLBACK(on_search_prev_clicked), app);
    gtk_box_append(GTK_BOX(search_box), prev_btn);

    GtkWidget *next_btn = gtk_button_new_from_icon_name("go-down-symbolic");
    gtk_widget_add_css_class(next_btn, "flat");
    gtk_widget_set_tooltip_text(next_btn, "Next (Enter)");
    g_signal_connect(next_btn, "clicked", G_CALLBACK(on_search_next_clicked), app);
    gtk_box_append(GTK_BOX(search_box), next_btn);

    GtkWidget *close_btn = gtk_button_new_from_icon_name("window-close-symbolic");
    gtk_widget_add_css_class(close_btn, "flat");
    g_signal_connect(close_btn, "clicked", G_CALLBACK(on_search_close_clicked), app);
    gtk_box_append(GTK_BOX(search_box), close_btn);

    /* replace row (hidden by default, shown with Ctrl+H) */
    app->replace_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_add_css_class(app->replace_row, "search-bar");
    gtk_widget_set_visible(app->replace_row, FALSE);

    app->replace_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(app->replace_entry), "Replace…");
    gtk_box_append(GTK_BOX(app->replace_row), app->replace_entry);

    GtkWidget *replace_btn = gtk_button_new_with_label("Replace");
    gtk_widget_add_css_class(replace_btn, "flat");
    g_signal_connect(replace_btn, "clicked", G_CALLBACK(on_replace_clicked), app);
    gtk_box_append(GTK_BOX(app->replace_row), replace_btn);

    GtkWidget *replace_all_btn = gtk_button_new_with_label("Replace All");
    gtk_widget_add_css_class(replace_all_btn, "flat");
    g_signal_connect(replace_all_btn, "clicked", G_CALLBACK(on_replace_all_clicked), app);
    gtk_box_append(GTK_BOX(app->replace_row), replace_all_btn);

    /* wrap search + replace in a vbox */
    GtkWidget *search_vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(search_vbox), search_box);
    gtk_box_append(GTK_BOX(search_vbox), app->replace_row);

    app->search_revealer = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(app->search_revealer),
                                      GTK_REVEALER_TRANSITION_TYPE_SLIDE_DOWN);
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->search_revealer), FALSE);
    gtk_revealer_set_child(GTK_REVEALER(app->search_revealer), search_vbox);

    /* search entry signals */
    g_signal_connect(app->search_entry, "changed",
                     G_CALLBACK(on_search_entry_changed), app);

    GtkEventController *search_key = gtk_event_controller_key_new();
    g_signal_connect(search_key, "key-pressed",
                     G_CALLBACK(on_search_entry_key), app);
    gtk_widget_add_controller(app->search_entry, search_key);

    GtkEventController *replace_key = gtk_event_controller_key_new();
    g_signal_connect(replace_key, "key-pressed",
                     G_CALLBACK(on_search_entry_key), app);
    gtk_widget_add_controller(app->replace_entry, replace_key);

    /* overlay: revealer on top of notebook */
    GtkWidget *nb_overlay = gtk_overlay_new();
    gtk_overlay_set_child(GTK_OVERLAY(nb_overlay), app->notebook);

    GtkWidget *revealer_wrap = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_valign(revealer_wrap, GTK_ALIGN_START);
    gtk_widget_set_halign(revealer_wrap, GTK_ALIGN_END);
    gtk_box_append(GTK_BOX(revealer_wrap), app->search_revealer);
    gtk_overlay_add_overlay(GTK_OVERLAY(nb_overlay), revealer_wrap);

    /* ── Global search panel ────────────────────────────────────────── */
    GtkWidget *gs_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(gs_box, "global-search-panel");

    GtkWidget *gs_hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_add_css_class(gs_hbox, "search-bar");

    app->global_search_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(app->global_search_entry),
                                    "Search in files… (Enter to search)");
    gtk_widget_set_hexpand(app->global_search_entry, TRUE);
    g_signal_connect(app->global_search_entry, "activate",
                     G_CALLBACK(on_global_search_activate), app);
    gtk_box_append(GTK_BOX(gs_hbox), app->global_search_entry);

    GtkWidget *gs_close = gtk_button_new_from_icon_name("window-close-symbolic");
    gtk_widget_add_css_class(gs_close, "flat");
    gtk_box_append(GTK_BOX(gs_hbox), gs_close);

    gtk_box_append(GTK_BOX(gs_box), gs_hbox);

    app->global_search_results = gtk_list_box_new();
    gtk_widget_add_css_class(app->global_search_results, "global-search-results");
    g_signal_connect(app->global_search_results, "row-activated",
                     G_CALLBACK(on_global_result_clicked), app);

    app->global_search_scrolled = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(app->global_search_scrolled),
                                    GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_size_request(app->global_search_scrolled, -1, 200);
    gtk_scrolled_window_set_child(
        GTK_SCROLLED_WINDOW(app->global_search_scrolled),
        app->global_search_results);
    gtk_box_append(GTK_BOX(gs_box), app->global_search_scrolled);

    app->global_search_revealer = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(app->global_search_revealer),
                                      GTK_REVEALER_TRANSITION_TYPE_SLIDE_UP);
    gtk_revealer_set_reveal_child(GTK_REVEALER(app->global_search_revealer), FALSE);
    gtk_revealer_set_child(GTK_REVEALER(app->global_search_revealer), gs_box);

    /* close button hides the revealer */
    g_object_set_data(G_OBJECT(gs_close), "ed-app", app);
    g_signal_connect(gs_close, "clicked", G_CALLBACK(on_gs_close_clicked), app);

    /* Escape in global search entry hides the panel */
    GtkEventController *gs_key = gtk_event_controller_key_new();
    g_object_set_data(G_OBJECT(gs_key), "ed-app", app);
    g_signal_connect(gs_key, "key-pressed",
        G_CALLBACK(on_global_search_key), app);
    gtk_widget_add_controller(app->global_search_entry, gs_key);

    /* wrap everything: notebook overlay + global search revealer */
    app->editor_overlay = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_vexpand(app->editor_overlay, TRUE);
    gtk_widget_set_hexpand(app->editor_overlay, TRUE);
    gtk_box_append(GTK_BOX(app->editor_overlay), nb_overlay);
    gtk_widget_set_vexpand(nb_overlay, TRUE);
    gtk_box_append(GTK_BOX(app->editor_overlay), app->global_search_revealer);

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

    /* Ctrl+Tab / Ctrl+Shift+Tab — switch tabs (no other modifier check) */
    if ((state & GDK_CONTROL_MASK) &&
        (keyval == GDK_KEY_Tab || keyval == GDK_KEY_ISO_Left_Tab)) {
        int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(app->notebook));
        if (n > 1) {
            int cur = gtk_notebook_get_current_page(GTK_NOTEBOOK(app->notebook));
            if (keyval == GDK_KEY_ISO_Left_Tab || (state & GDK_SHIFT_MASK))
                gtk_notebook_set_current_page(GTK_NOTEBOOK(app->notebook),
                                               (cur - 1 + n) % n);
            else
                gtk_notebook_set_current_page(GTK_NOTEBOOK(app->notebook),
                                               (cur + 1) % n);
        }
        return TRUE;
    }

    if (!(state & GDK_CONTROL_MASK))
        return FALSE;

    switch (keyval) {
    case GDK_KEY_s:
    case GDK_KEY_S:
        if (state & GDK_SHIFT_MASK)
            save_as_current_tab(app);
        else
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
    case GDK_KEY_f:
    case GDK_KEY_F:
        if (state & GDK_SHIFT_MASK)
            show_global_search(app);
        else
            show_search_bar(app);
        return TRUE;
    case GDK_KEY_h:
        show_replace_bar(app);
        return TRUE;
    case GDK_KEY_g:
        show_goto_line_dialog(app);
        return TRUE;
    case GDK_KEY_z:
    case GDK_KEY_Z:
    {
        TabInfo *tab = get_current_tab(app);
        if (tab) {
            if (state & GDK_SHIFT_MASK)
                gtk_text_buffer_redo(GTK_TEXT_BUFFER(tab->buffer));
            else
                gtk_text_buffer_undo(GTK_TEXT_BUFFER(tab->buffer));
        }
        return TRUE;
    }
    case GDK_KEY_1:
        on_toggle_files(NULL, app);
        return TRUE;
    case GDK_KEY_2:
        on_toggle_terminal(NULL, app);
        return TRUE;
    case GDK_KEY_plus:
    case GDK_KEY_equal:     /* Ctrl+= (unshifted +) */
    {
        MdPreviewTab *mdp = md_get_current_preview(app);
        if (mdp) {
            md_zoom(mdp, 0.1);
        } else if (app->editor_font_size < 72) {
            app->editor_font_size++;
            apply_editor_settings(app);
        }
        return TRUE;
    }
    case GDK_KEY_minus:
    {
        MdPreviewTab *mdp = md_get_current_preview(app);
        if (mdp) {
            md_zoom(mdp, -0.1);
        } else if (app->editor_font_size > 6) {
            app->editor_font_size--;
            apply_editor_settings(app);
        }
        return TRUE;
    }
    case GDK_KEY_backslash:
        if (state & GDK_SHIFT_MASK)
            toggle_split_view(app, GTK_ORIENTATION_VERTICAL);
        else
            toggle_split_view(app, GTK_ORIENTATION_HORIZONTAL);
        return TRUE;
    case GDK_KEY_m:
    case GDK_KEY_M:
    {
        /* Ctrl+M or Ctrl+Shift+M — toggle markdown preview */
        TabInfo *tab = get_current_tab(app);
        g_printerr("Ctrl+M: tab=%p, avail=%d, is_md=%d, path=%s\n",
                  (void*)tab,
                  md_preview_available(),
                  tab ? is_markdown_file(tab->filepath) : 0,
                  tab && tab->filepath ? tab->filepath : "(null)");
        if (tab && md_preview_available() && is_markdown_file(tab->filepath))
            md_toggle_preview(app, tab);
        return TRUE;
    }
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
    GtkWidget *debounce_spin;
    GtkWidget *highlight_line_check;
    GtkWidget *dark_mode_check;
    GtkWidget *show_browser_check;
    GtkWidget *show_terminal_check;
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

    app->debounce_ms = gtk_spin_button_get_value_as_int(
        GTK_SPIN_BUTTON(sd->debounce_spin));

    app->highlight_current_line = gtk_check_button_get_active(
        GTK_CHECK_BUTTON(sd->highlight_line_check));

    gboolean new_dark = gtk_check_button_get_active(
        GTK_CHECK_BUTTON(sd->dark_mode_check));
    gboolean theme_changed = (new_dark != app->dark_mode);
    app->dark_mode = new_dark;

    guint sel = gtk_drop_down_get_selected(GTK_DROP_DOWN(sd->theme_dropdown));
    if (sd->scheme_ids && sd->scheme_ids[sel]) {
        g_free(app->style_scheme);
        app->style_scheme = g_strdup(sd->scheme_ids[sel]);
    }

    /* toggle panel visibility */
    gboolean show_browser = gtk_check_button_get_active(
        GTK_CHECK_BUTTON(sd->show_browser_check));
    gboolean show_terminal = gtk_check_button_get_active(
        GTK_CHECK_BUTTON(sd->show_terminal_check));
    gtk_widget_set_visible(app->file_panel, show_browser);
    gtk_widget_set_visible(app->term_box, show_terminal);

    if (theme_changed)
        load_css(app->dark_mode);
    apply_editor_settings(app);
    apply_style_scheme(app);
    apply_browser_font(app);
    apply_terminal_font(app);
    save_settings(app);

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

    /* file browser debounce */
    GtkWidget *db_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *db_lbl = gtk_label_new("File refresh delay (ms)");
    gtk_widget_add_css_class(db_lbl, "dim-label");
    gtk_box_append(GTK_BOX(db_box), db_lbl);
    sd->debounce_spin = gtk_spin_button_new_with_range(100, 2000, 50);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(sd->debounce_spin),
                              app->debounce_ms);
    gtk_box_append(GTK_BOX(db_box), sd->debounce_spin);
    gtk_box_append(GTK_BOX(vbox), db_box);

    /* highlight current line */
    sd->highlight_line_check = gtk_check_button_new_with_label("Highlight current line");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(sd->highlight_line_check),
                                app->highlight_current_line);
    gtk_box_append(GTK_BOX(vbox), sd->highlight_line_check);

    /* panel visibility */
    sd->show_browser_check = gtk_check_button_new_with_label("Show file browser");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(sd->show_browser_check),
                                gtk_widget_get_visible(app->file_panel));
    gtk_box_append(GTK_BOX(vbox), sd->show_browser_check);

    sd->show_terminal_check = gtk_check_button_new_with_label("Show terminal");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(sd->show_terminal_check),
                                gtk_widget_get_visible(app->term_box));
    gtk_box_append(GTK_BOX(vbox), sd->show_terminal_check);

    /* dark mode toggle */
    sd->dark_mode_check = gtk_check_button_new_with_label("Dark mode");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(sd->dark_mode_check),
                                app->dark_mode);
    gtk_box_append(GTK_BOX(vbox), sd->dark_mode_check);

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

G_GNUC_BEGIN_IGNORE_DEPRECATIONS
static void on_open_dir_response(GtkDialog *dialog, int response, gpointer data)
{
    EdApp *app = data;
    if (response == GTK_RESPONSE_ACCEPT) {
        GtkFileChooser *chooser = GTK_FILE_CHOOSER(dialog);
        GFile *folder = gtk_file_chooser_get_file(chooser);
        if (folder) {
            char *path = g_file_get_path(folder);
            if (path) {
                if (chdir(path) == 0) {
                    refresh_file_browser(app);
                    char *q_path = g_shell_quote(path);
                    char *cmd = g_strdup_printf("cd %s\n", q_path);
                    g_free(q_path);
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
    gtk_window_destroy(GTK_WINDOW(dialog));
}

/* ── SSH remote directory dialog ───────────────────────────────────── */

static void on_ssh_open_dir_response(GtkDialog *dialog, int response,
                                      gpointer data)
{
    EdApp *app = data;
    if (response == GTK_RESPONSE_ACCEPT) {
        GtkWidget *entry = g_object_get_data(G_OBJECT(dialog), "path-entry");
        const char *path = gtk_editable_get_text(GTK_EDITABLE(entry));
        if (path && path[0]) {
            /* verify directory exists on remote */
            char *q = g_shell_quote(path);
            char *cmd = g_strdup_printf("test -d %s && echo OK", q);
            char *out = ssh_run(app, cmd);
            g_free(cmd);
            g_free(q);
            if (out && g_str_has_prefix(out, "OK")) {
                /* clear existing entries and populate with new remote dir */
                g_list_store_remove_all(app->file_store);
                populate_file_store_remote(app, path, app->file_store);
                gtk_label_set_text(GTK_LABEL(app->file_header_label),
                                   path);
            }
            g_free(out);
        }
    }
    gtk_window_destroy(GTK_WINDOW(dialog));
}

static void on_ssh_dir_entry_activate(GtkEntry *entry G_GNUC_UNUSED,
                                       gpointer data)
{
    GtkDialog *dialog = GTK_DIALOG(data);
    gtk_dialog_response(dialog, GTK_RESPONSE_ACCEPT);
}

G_GNUC_BEGIN_IGNORE_DEPRECATIONS
static void on_action_open_dir(GSimpleAction *action G_GNUC_UNUSED,
                               GVariant *param G_GNUC_UNUSED, gpointer data)
{
    EdApp *app = data;

    if (app->ssh_connected) {
        /* SSH: simple path entry dialog */
        GtkWidget *dialog = gtk_dialog_new_with_buttons(
            "Open Remote Directory", GTK_WINDOW(app->window),
            GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
            "_Cancel", GTK_RESPONSE_CANCEL,
            "_Open", GTK_RESPONSE_ACCEPT,
            NULL);
        gtk_window_set_default_size(GTK_WINDOW(dialog), 500, -1);

        GtkWidget *content = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
        gtk_box_set_spacing(GTK_BOX(content), 8);

        GtkWidget *label = gtk_label_new("Remote directory path:");
        gtk_widget_set_halign(label, GTK_ALIGN_START);
        gtk_widget_set_margin_start(label, 12);
        gtk_widget_set_margin_top(label, 8);
        gtk_box_append(GTK_BOX(content), label);

        GtkWidget *entry = gtk_entry_new();
        gtk_editable_set_text(GTK_EDITABLE(entry), "/home");
        gtk_widget_set_margin_start(entry, 12);
        gtk_widget_set_margin_end(entry, 12);
        gtk_widget_set_margin_bottom(entry, 8);
        gtk_box_append(GTK_BOX(content), entry);

        g_object_set_data(G_OBJECT(dialog), "path-entry", entry);
        g_signal_connect(entry, "activate",
                         G_CALLBACK(on_ssh_dir_entry_activate), dialog);
        g_signal_connect(dialog, "response",
                         G_CALLBACK(on_ssh_open_dir_response), app);

        gtk_window_present(GTK_WINDOW(dialog));
        gtk_widget_grab_focus(entry);
        return;
    }

    GtkWidget *dialog = gtk_file_chooser_dialog_new(
        "Open Directory", GTK_WINDOW(app->window),
        GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER,
        "_Cancel", GTK_RESPONSE_CANCEL,
        "_Open", GTK_RESPONSE_ACCEPT,
        NULL);
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dialog), 800, 500);
    g_signal_connect(dialog, "response",
                     G_CALLBACK(on_open_dir_response), app);
    gtk_window_present(GTK_WINDOW(dialog));
}
G_GNUC_END_IGNORE_DEPRECATIONS

static void on_action_save(GSimpleAction *action G_GNUC_UNUSED,
                           GVariant *param G_GNUC_UNUSED, gpointer data)
{
    save_current_tab((EdApp *)data);
}

static void on_action_save_as(GSimpleAction *action G_GNUC_UNUSED,
                              GVariant *param G_GNUC_UNUSED, gpointer data)
{
    save_as_current_tab((EdApp *)data);
}

static void on_action_close_tab(GSimpleAction *action G_GNUC_UNUSED,
                                GVariant *param G_GNUC_UNUSED, gpointer data)
{
    close_current_tab((EdApp *)data);
}

/* ── Go-to-Line dialog ─────────────────────────────────────────────── */

static void on_goto_line_response(GtkButton *btn G_GNUC_UNUSED, gpointer data);

typedef struct {
    EdApp *app;
    GtkWidget *dialog;
    GtkWidget *entry;
} GotoLineDialog;

static gboolean on_goto_key(GtkEventControllerKey *ctrl G_GNUC_UNUSED,
                              guint keyval, guint keycode G_GNUC_UNUSED,
                              GdkModifierType state G_GNUC_UNUSED, gpointer data)
{
    GotoLineDialog *gd = data;
    if (keyval == GDK_KEY_Escape) {
        gtk_window_destroy(GTK_WINDOW(gd->dialog));
        g_free(gd);
        return TRUE;
    }
    if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter) {
        on_goto_line_response(NULL, gd);
        return TRUE;
    }
    return FALSE;
}

static void on_goto_line_response(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    GotoLineDialog *gd = data;
    const char *text = gtk_editable_get_text(GTK_EDITABLE(gd->entry));
    int line = atoi(text);
    if (line > 0) {
        TabInfo *tab = get_current_tab(gd->app);
        if (tab) {
            GtkTextIter iter;
            gtk_text_buffer_get_iter_at_line(GTK_TEXT_BUFFER(tab->buffer),
                                              &iter, line - 1);
            gtk_text_buffer_place_cursor(GTK_TEXT_BUFFER(tab->buffer), &iter);
            gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(tab->view),
                                          &iter, 0.2, FALSE, 0, 0);
            gtk_widget_grab_focus(GTK_WIDGET(tab->view));
        }
    }
    gtk_window_destroy(GTK_WINDOW(gd->dialog));
    g_free(gd);
}

void show_goto_line_dialog(EdApp *app)
{
    GotoLineDialog *gd = g_new0(GotoLineDialog, 1);
    gd->app = app;

    gd->dialog = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(gd->dialog), "Go to Line");
    gtk_window_set_transient_for(GTK_WINDOW(gd->dialog), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(gd->dialog), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(gd->dialog), 260, -1);
    gtk_window_set_resizable(GTK_WINDOW(gd->dialog), FALSE);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_start(box, 12);
    gtk_widget_set_margin_end(box, 12);
    gtk_widget_set_margin_top(box, 12);
    gtk_widget_set_margin_bottom(box, 12);

    GtkWidget *lbl = gtk_label_new("Line:");
    gtk_box_append(GTK_BOX(box), lbl);

    gd->entry = gtk_entry_new();
    gtk_entry_set_input_purpose(GTK_ENTRY(gd->entry), GTK_INPUT_PURPOSE_DIGITS);
    gtk_widget_set_hexpand(gd->entry, TRUE);
    gtk_box_append(GTK_BOX(box), gd->entry);

    GtkWidget *go_btn = gtk_button_new_with_label("Go");
    gtk_widget_add_css_class(go_btn, "suggested-action");
    g_signal_connect(go_btn, "clicked", G_CALLBACK(on_goto_line_response), gd);
    gtk_box_append(GTK_BOX(box), go_btn);

    GtkEventController *key = gtk_event_controller_key_new();
    g_signal_connect(key, "key-pressed", G_CALLBACK(on_goto_key), gd);
    gtk_widget_add_controller(gd->entry, key);

    gtk_window_set_child(GTK_WINDOW(gd->dialog), box);
    gtk_window_present(GTK_WINDOW(gd->dialog));
    gtk_widget_grab_focus(gd->entry);
}

static void on_action_find(GSimpleAction *action G_GNUC_UNUSED,
                           GVariant *param G_GNUC_UNUSED, gpointer data)
{
    show_search_bar((EdApp *)data);
}

static void on_action_find_replace(GSimpleAction *action G_GNUC_UNUSED,
                                    GVariant *param G_GNUC_UNUSED, gpointer data)
{
    show_replace_bar((EdApp *)data);
}

static void on_action_undo(GSimpleAction *action G_GNUC_UNUSED,
                           GVariant *param G_GNUC_UNUSED, gpointer data)
{
    TabInfo *tab = get_current_tab((EdApp *)data);
    if (tab) gtk_text_buffer_undo(GTK_TEXT_BUFFER(tab->buffer));
}

static void on_action_redo(GSimpleAction *action G_GNUC_UNUSED,
                           GVariant *param G_GNUC_UNUSED, gpointer data)
{
    TabInfo *tab = get_current_tab((EdApp *)data);
    if (tab) gtk_text_buffer_redo(GTK_TEXT_BUFFER(tab->buffer));
}

static void on_action_goto_line(GSimpleAction *action G_GNUC_UNUSED,
                                 GVariant *param G_GNUC_UNUSED, gpointer data)
{
    show_goto_line_dialog((EdApp *)data);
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

    stop_ssh_file_polling(app);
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
    { "save-as",         on_action_save_as,         NULL, NULL, NULL, {0} },
    { "close-tab",       on_action_close_tab,       NULL, NULL, NULL, {0} },
    { "undo",            on_action_undo,             NULL, NULL, NULL, {0} },
    { "redo",            on_action_redo,             NULL, NULL, NULL, {0} },
    { "find",            on_action_find,             NULL, NULL, NULL, {0} },
    { "find-replace",    on_action_find_replace,     NULL, NULL, NULL, {0} },
    { "goto-line",       on_action_goto_line,        NULL, NULL, NULL, {0} },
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
    g_menu_append(file_menu, "Save As…",        "app.save-as");
    g_menu_append(file_menu, "Close Tab",       "app.close-tab");

    GMenu *edit_menu = g_menu_new();
    g_menu_append(edit_menu, "Undo",               "app.undo");
    g_menu_append(edit_menu, "Redo",               "app.redo");
    g_menu_append(edit_menu, "Find…",              "app.find");
    g_menu_append(edit_menu, "Find and Replace…", "app.find-replace");
    g_menu_append(edit_menu, "Go to Line…",       "app.goto-line");
    g_menu_append(edit_menu, "Settings…",         "app.settings");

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

/* ── Session save / restore ─────────────────────────────────────────── */

static char *session_path(void)
{
    char *dir = g_build_filename(g_get_user_config_dir(), "ed", NULL);
    g_mkdir_with_parents(dir, 0755);
    char *path = g_build_filename(dir, "session.ini", NULL);
    g_free(dir);
    return path;
}

static void save_session(EdApp *app)
{
    GKeyFile *kf = g_key_file_new();
    int n = 0;
    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app->tabs, i);
        if (!t->filepath) continue;        /* skip untitled tabs */
        if (t->mmap_data) continue;         /* skip mmap viewers */

        char key[64];
        g_snprintf(key, sizeof(key), "tab%d", n);
        g_key_file_set_string(kf, "session", key, t->filepath);

        /* save cursor position */
        GtkTextIter iter;
        GtkTextBuffer *buf = GTK_TEXT_BUFFER(t->buffer);
        gtk_text_buffer_get_iter_at_mark(buf, &iter,
            gtk_text_buffer_get_insert(buf));
        int line = gtk_text_iter_get_line(&iter);
        int col  = gtk_text_iter_get_line_offset(&iter);

        g_snprintf(key, sizeof(key), "tab%d-line", n);
        g_key_file_set_integer(kf, "session", key, line);
        g_snprintf(key, sizeof(key), "tab%d-col", n);
        g_key_file_set_integer(kf, "session", key, col);
        n++;
    }
    g_key_file_set_integer(kf, "session", "count", n);

    /* save active tab index */
    int current = gtk_notebook_get_current_page(GTK_NOTEBOOK(app->notebook));
    g_key_file_set_integer(kf, "session", "active", current);

    /* save file browser directory (cwd) */
    char *cwd = g_get_current_dir();
    g_key_file_set_string(kf, "session", "directory", cwd);
    g_free(cwd);

    /* save window geometry and paned positions */
    g_key_file_set_integer(kf, "layout", "window-width",
                            gtk_widget_get_width(app->window));
    g_key_file_set_integer(kf, "layout", "window-height",
                            gtk_widget_get_height(app->window));
    g_key_file_set_integer(kf, "layout", "outer-paned",
                            gtk_paned_get_position(GTK_PANED(app->outer_paned)));
    g_key_file_set_integer(kf, "layout", "inner-paned",
                            gtk_paned_get_position(GTK_PANED(app->inner_paned)));

    char *path = session_path();
    g_key_file_save_to_file(kf, path, NULL);
    g_free(path);
    g_key_file_free(kf);
}

static void restore_session(EdApp *app)
{
    char *path = session_path();
    GKeyFile *kf = g_key_file_new();
    if (!g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL)) {
        g_free(path);
        g_key_file_free(kf);
        return;
    }
    g_free(path);

    /* restore file browser directory (populate happens later in activate) */
    char *saved_dir = g_key_file_get_string(kf, "session", "directory", NULL);
    if (saved_dir && saved_dir[0] == '/' &&
        g_file_test(saved_dir, G_FILE_TEST_IS_DIR)) {
        chdir(saved_dir);
    }
    g_free(saved_dir);

    int count = g_key_file_get_integer(kf, "session", "count", NULL);
    for (int i = 0; i < count; i++) {
        char key[64];
        g_snprintf(key, sizeof(key), "tab%d", i);
        char *filepath = g_key_file_get_string(kf, "session", key, NULL);
        if (!filepath) continue;

        /* skip files that no longer exist (local only) */
        if (filepath[0] == '/' && !g_file_test(filepath, G_FILE_TEST_EXISTS)) {
            g_free(filepath);
            continue;
        }

        if (app->ssh_connected && filepath[0] != '/')
            open_remote_file_in_tab(app, filepath);
        else
            open_file_in_tab(app, filepath);

        /* restore cursor position */
        TabInfo *tab = get_current_tab(app);
        if (tab && tab->buffer) {
            g_snprintf(key, sizeof(key), "tab%d-line", i);
            int line = g_key_file_get_integer(kf, "session", key, NULL);
            g_snprintf(key, sizeof(key), "tab%d-col", i);
            int col = g_key_file_get_integer(kf, "session", key, NULL);

            GtkTextIter iter;
            gtk_text_buffer_get_iter_at_line_offset(
                GTK_TEXT_BUFFER(tab->buffer), &iter, line, col);
            gtk_text_buffer_place_cursor(GTK_TEXT_BUFFER(tab->buffer), &iter);
        }
        g_free(filepath);
    }

    /* restore active tab */
    int active = g_key_file_get_integer(kf, "session", "active", NULL);
    int pages = gtk_notebook_get_n_pages(GTK_NOTEBOOK(app->notebook));
    if (active >= 0 && active < pages)
        gtk_notebook_set_current_page(GTK_NOTEBOOK(app->notebook), active);

    /* restore window geometry and paned positions */
    if (g_key_file_has_key(kf, "layout", "window-width", NULL)) {
        int w = g_key_file_get_integer(kf, "layout", "window-width", NULL);
        int h = g_key_file_get_integer(kf, "layout", "window-height", NULL);
        if (w > 100 && h > 100)
            gtk_window_set_default_size(GTK_WINDOW(app->window), w, h);
    }
    if (g_key_file_has_key(kf, "layout", "outer-paned", NULL)) {
        int pos = g_key_file_get_integer(kf, "layout", "outer-paned", NULL);
        if (pos > 0)
            gtk_paned_set_position(GTK_PANED(app->outer_paned), pos);
    }
    if (g_key_file_has_key(kf, "layout", "inner-paned", NULL)) {
        int pos = g_key_file_get_integer(kf, "layout", "inner-paned", NULL);
        if (pos > 0)
            gtk_paned_set_position(GTK_PANED(app->inner_paned), pos);
    }

    g_key_file_free(kf);
}

/* ── Window close guard ────────────────────────────────────────────── */

static void on_window_close_response(GObject *source, GAsyncResult *result,
                                      gpointer data)
{
    GtkAlertDialog *dlg = GTK_ALERT_DIALOG(source);
    EdApp *app = data;
    int choice = gtk_alert_dialog_choose_finish(dlg, result, NULL);

    if (choice == 0) {
        /* Save All — save each modified tab */
        for (guint i = 0; i < app->tabs->len; i++) {
            TabInfo *t = g_ptr_array_index(app->tabs, i);
            if (t->modified && t->filepath) {
                int pg = gtk_notebook_page_num(GTK_NOTEBOOK(app->notebook), t->page_widget);
                if (pg >= 0) gtk_notebook_set_current_page(GTK_NOTEBOOK(app->notebook), pg);
                save_current_tab(app);
            }
        }
        save_session(app);
        gtk_window_destroy(GTK_WINDOW(app->window));
    } else if (choice == 1) {
        /* Discard All */
        save_session(app);
        gtk_window_destroy(GTK_WINDOW(app->window));
    }
    /* Cancel: do nothing */
}

static gboolean on_window_close_request(GtkWindow *win G_GNUC_UNUSED,
                                         gpointer data)
{
    EdApp *app = data;

    /* check if any tabs have unsaved changes */
    int unsaved = 0;
    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app->tabs, i);
        if (t->modified) unsaved++;
    }
    if (unsaved == 0) { save_session(app); return FALSE; } /* allow close */

    char *msg = g_strdup_printf("You have %d unsaved file%s.",
                                 unsaved, unsaved > 1 ? "s" : "");
    GtkAlertDialog *dlg = gtk_alert_dialog_new("%s", msg);
    g_free(msg);
    gtk_alert_dialog_set_detail(dlg, "Do you want to save before closing?");
    const char *buttons[] = { "Save All", "Discard All", "Cancel", NULL };
    gtk_alert_dialog_set_buttons(dlg, buttons);
    gtk_alert_dialog_set_cancel_button(dlg, 2);
    gtk_alert_dialog_set_default_button(dlg, 0);

    gtk_alert_dialog_choose(dlg, GTK_WINDOW(app->window), NULL,
                             on_window_close_response, app);
    g_object_unref(dlg);
    return TRUE; /* block close until dialog answered */
}

/* ── Settings persistence ──────────────────────────────────────────── */

static char *settings_path(void)
{
    char *dir = g_build_filename(g_get_user_config_dir(), "ed", NULL);
    g_mkdir_with_parents(dir, 0755);
    char *path = g_build_filename(dir, "settings.ini", NULL);
    g_free(dir);
    return path;
}

static void save_settings(EdApp *app)
{
    GKeyFile *kf = g_key_file_new();
    g_key_file_set_string(kf,  "editor", "font",       app->editor_font);
    g_key_file_set_integer(kf, "editor", "font-size",   app->editor_font_size);
    g_key_file_set_boolean(kf, "editor", "line-numbers", app->show_line_numbers);
    g_key_file_set_integer(kf, "editor", "line-number-size", app->line_number_font_size);
    g_key_file_set_double(kf,  "editor", "line-height", app->line_height);
    g_key_file_set_string(kf,  "editor", "scheme",      app->style_scheme);
    g_key_file_set_string(kf,  "browser", "font",       app->browser_font);
    g_key_file_set_integer(kf, "browser", "font-size",   app->browser_font_size);
    g_key_file_set_string(kf,  "terminal", "font",      app->terminal_font);
    g_key_file_set_integer(kf, "terminal", "font-size",  app->terminal_font_size);
    g_key_file_set_integer(kf, "browser", "debounce-ms", app->debounce_ms);
    g_key_file_set_boolean(kf, "editor", "dark-mode", app->dark_mode);
    g_key_file_set_boolean(kf, "editor", "highlight-current-line", app->highlight_current_line);
    g_key_file_set_boolean(kf, "view", "show-browser",
                            gtk_widget_get_visible(app->file_panel));
    g_key_file_set_boolean(kf, "view", "show-terminal",
                            gtk_widget_get_visible(app->term_box));

    char *path = settings_path();
    g_key_file_save_to_file(kf, path, NULL);
    g_free(path);
    g_key_file_free(kf);
}

static void load_settings(EdApp *app)
{
    char *path = settings_path();
    GKeyFile *kf = g_key_file_new();
    if (!g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL)) {
        g_free(path);
        g_key_file_free(kf);
        return;
    }
    g_free(path);

    char *s;
    s = g_key_file_get_string(kf, "editor", "font", NULL);
    if (s) { g_free(app->editor_font); app->editor_font = s; }
    app->editor_font_size = g_key_file_get_integer(kf, "editor", "font-size", NULL) ?: app->editor_font_size;
    app->show_line_numbers = g_key_file_has_key(kf, "editor", "line-numbers", NULL)
        ? g_key_file_get_boolean(kf, "editor", "line-numbers", NULL) : app->show_line_numbers;
    app->line_number_font_size = g_key_file_get_integer(kf, "editor", "line-number-size", NULL) ?: app->line_number_font_size;
    double lh = g_key_file_get_double(kf, "editor", "line-height", NULL);
    if (lh >= 0.8 && lh <= 3.0) app->line_height = lh;
    s = g_key_file_get_string(kf, "editor", "scheme", NULL);
    if (s) { g_free(app->style_scheme); app->style_scheme = s; }
    s = g_key_file_get_string(kf, "browser", "font", NULL);
    if (s) { g_free(app->browser_font); app->browser_font = s; }
    app->browser_font_size = g_key_file_get_integer(kf, "browser", "font-size", NULL) ?: app->browser_font_size;
    s = g_key_file_get_string(kf, "terminal", "font", NULL);
    if (s) { g_free(app->terminal_font); app->terminal_font = s; }
    app->terminal_font_size = g_key_file_get_integer(kf, "terminal", "font-size", NULL) ?: app->terminal_font_size;
    {
        int db = g_key_file_get_integer(kf, "browser", "debounce-ms", NULL);
        if (db >= 100 && db <= 2000) app->debounce_ms = db;
    }
    if (g_key_file_has_key(kf, "editor", "dark-mode", NULL))
        app->dark_mode = g_key_file_get_boolean(kf, "editor", "dark-mode", NULL);
    if (g_key_file_has_key(kf, "editor", "highlight-current-line", NULL))
        app->highlight_current_line = g_key_file_get_boolean(kf, "editor", "highlight-current-line", NULL);
    if (g_key_file_has_key(kf, "view", "show-browser", NULL))
        app->show_browser = g_key_file_get_boolean(kf, "view", "show-browser", NULL);
    if (g_key_file_has_key(kf, "view", "show-terminal", NULL))
        app->show_terminal = g_key_file_get_boolean(kf, "view", "show-terminal", NULL);

    g_key_file_free(kf);
}

/* ── Activate ──────────────────────────────────────────────────────── */

static void activate(GtkApplication *gtkapp, gpointer data)
{
    EdApp *app = data;
    app->app = gtkapp;

    load_css(app->dark_mode);

    /* actions & menubar */
    g_action_map_add_action_entries(G_ACTION_MAP(gtkapp), app_actions,
                                    G_N_ELEMENTS(app_actions), app);
    gtk_application_set_menubar(gtkapp, build_menubar());

    app->window = gtk_application_window_new(gtkapp);
    g_object_set_data(G_OBJECT(app->window), "ed-app", app);
    gtk_application_window_set_show_menubar(
        GTK_APPLICATION_WINDOW(app->window), TRUE);
    gtk_window_set_title(GTK_WINDOW(app->window), "ed");
    gtk_window_set_default_size(GTK_WINDOW(app->window), 1200, 800);
    g_signal_connect(app->window, "close-request",
                     G_CALLBACK(on_window_close_request), app);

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
    gtk_paned_set_start_child(GTK_PANED(app->inner_paned), app->editor_overlay);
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
    app->pos_label = gtk_label_new("");
    gtk_widget_set_halign(app->pos_label, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(app->statusbar), app->pos_label);

    app->lang_label = gtk_label_new("Plain Text");
    gtk_widget_set_halign(app->lang_label, GTK_ALIGN_END);
    gtk_widget_set_hexpand(app->lang_label, TRUE);
    gtk_box_append(GTK_BOX(app->statusbar), app->lang_label);
    gtk_box_append(GTK_BOX(vbox), app->statusbar);

    /* apply saved settings to UI */
    apply_editor_settings(app);
    apply_browser_font(app);
    apply_terminal_font(app);
    gtk_widget_set_visible(app->file_panel, app->show_browser);
    gtk_widget_set_visible(app->term_box, app->show_terminal);

    update_statusbar(app);
    restore_session(app);
    /* file browser initial populate (restore_session may have changed cwd) */
    refresh_file_browser(app);
    gtk_window_present(GTK_WINDOW(app->window));

}

/* ── Main ──────────────────────────────────────────────────────────── */

int main(int argc, char *argv[])
{
    EdApp app = {0};
    app.inotify_fd = -1;
    app.inotify_wd = -1;
    app.tabs = g_ptr_array_new();
    app.tab_map = g_hash_table_new(g_direct_hash, g_direct_equal);
    app.git_statuses = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    app.ssh_port = 22;
    app.debounce_ms = 300;
    app.editor_font = g_strdup("Monospace");
    app.editor_font_size = 15;
    app.browser_font = g_strdup("Sans");
    app.browser_font_size = 13;
    app.terminal_font = g_strdup("Monospace");
    app.terminal_font_size = 11;
    app.show_line_numbers = TRUE;
    app.line_number_font_size = 11;
    app.line_height = 1.2;
    app.highlight_current_line = FALSE;
    app.show_browser = TRUE;
    app.show_terminal = TRUE;
    app.style_scheme = g_strdup("classic");
    load_settings(&app);

    GtkApplication *gtkapp = gtk_application_new("com.ed.ide",
                                                  G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(gtkapp, "activate", G_CALLBACK(activate), &app);

    int status = g_application_run(G_APPLICATION(gtkapp), argc, argv);

    if (app.ssh_connected)
        ssh_stop_master(&app);

    for (guint i = 0; i < app.tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app.tabs, i);
        g_clear_object(&t->search_ctx);
        g_free(t->filepath);
        g_free(t);
    }
    g_ptr_array_free(app.tabs, TRUE);
    g_hash_table_destroy(app.tab_map);
    g_hash_table_destroy(app.git_statuses);
    g_free(app.git_root);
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
    g_clear_object(&app.word_provider);
    g_clear_object(&app.search_settings);
    g_clear_object(&app.context_item);
    g_free(app.context_parent_dir);
    g_object_unref(gtkapp);

    return status;
}
