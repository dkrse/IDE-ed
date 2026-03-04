#include "ed.h"

/* ── Helpers ───────────────────────────────────────────────────────── */

VteTerminal *get_current_terminal(EdApp *app)
{
    int page = gtk_notebook_get_current_page(GTK_NOTEBOOK(app->term_notebook));
    if (page < 0) return NULL;
    GtkWidget *scrolled = gtk_notebook_get_nth_page(
        GTK_NOTEBOOK(app->term_notebook), page);
    if (!scrolled) return NULL;
    GtkWidget *child = gtk_scrolled_window_get_child(
        GTK_SCROLLED_WINDOW(scrolled));
    return child ? VTE_TERMINAL(child) : NULL;
}

/* Light terminal colors — shared by all tabs */
static void apply_colors(VteTerminal *term)
{
    GdkRGBA bg = {1.000, 1.000, 1.000, 1.0};
    GdkRGBA fg = {0.200, 0.200, 0.200, 1.0};
    GdkRGBA palette[16] = {
        {0.200, 0.200, 0.200, 1.0},
        {0.796, 0.294, 0.275, 1.0},
        {0.325, 0.600, 0.278, 1.0},
        {0.706, 0.553, 0.212, 1.0},
        {0.247, 0.498, 0.831, 1.0},
        {0.584, 0.306, 0.718, 1.0},
        {0.200, 0.561, 0.608, 1.0},
        {0.800, 0.800, 0.800, 1.0},
        {0.533, 0.533, 0.533, 1.0},
        {0.878, 0.424, 0.412, 1.0},
        {0.443, 0.710, 0.388, 1.0},
        {0.839, 0.694, 0.349, 1.0},
        {0.400, 0.620, 0.900, 1.0},
        {0.702, 0.455, 0.820, 1.0},
        {0.318, 0.682, 0.733, 1.0},
        {0.960, 0.960, 0.960, 1.0},
    };
    vte_terminal_set_colors(term, &fg, &bg, palette, 16);
}

static void apply_font_to(EdApp *app, VteTerminal *term)
{
    char *desc_str = g_strdup_printf("%s %d", app->terminal_font,
                                     app->terminal_font_size);
    PangoFontDescription *font = pango_font_description_from_string(desc_str);
    vte_terminal_set_font(term, font);
    pango_font_description_free(font);
    g_free(desc_str);
}

/* ── Tab close ─────────────────────────────────────────────────────── */

static void on_term_tab_close(GtkButton *btn, gpointer data G_GNUC_UNUSED)
{
    EdApp *app = g_object_get_data(G_OBJECT(btn), "ed-app");
    GtkWidget *scrolled = g_object_get_data(G_OBJECT(btn), "ed-scrolled");
    int page = gtk_notebook_page_num(GTK_NOTEBOOK(app->term_notebook), scrolled);
    if (page < 0) return;

    gtk_notebook_remove_page(GTK_NOTEBOOK(app->term_notebook), page);

    /* always keep at least one terminal */
    if (gtk_notebook_get_n_pages(GTK_NOTEBOOK(app->term_notebook)) == 0)
        add_terminal_tab(app);
}

/* ── Child exited ──────────────────────────────────────────────────── */

static void on_terminal_child_exited(VteTerminal *term,
                                     int status G_GNUC_UNUSED,
                                     gpointer data)
{
    EdApp *app = data;

    if (app->ssh_connected) {
        stop_ssh_file_polling(app);
        app->ssh_connected = FALSE;
        g_free(app->ssh_host); app->ssh_host = NULL;
        g_free(app->ssh_user); app->ssh_user = NULL;
        g_free(app->ssh_ctl_path); app->ssh_ctl_path = NULL;
        refresh_file_browser(app);
    }

    /* respawn shell in this same terminal */
    spawn_local_shell_in(app, term);
}

/* ── Spawn ─────────────────────────────────────────────────────────── */

void spawn_local_shell_in(EdApp *app G_GNUC_UNUSED, VteTerminal *term)
{
    const char *shell = g_getenv("SHELL");
    if (!shell) shell = "/bin/bash";

    const char *argv[] = { shell, NULL };
    vte_terminal_spawn_async(
        term, VTE_PTY_DEFAULT, NULL,
        (char **)argv, NULL, G_SPAWN_DEFAULT,
        NULL, NULL, NULL, -1, NULL, NULL, NULL);
}

/* ── Add terminal tab ──────────────────────────────────────────────── */

void add_terminal_tab(EdApp *app)
{
    VteTerminal *term = VTE_TERMINAL(vte_terminal_new());
    vte_terminal_set_scroll_on_output(term, TRUE);
    vte_terminal_set_scrollback_lines(term, 10000);
    apply_font_to(app, term);
    apply_colors(term);

    GtkWidget *scrolled = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scrolled, TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled),
                                  GTK_WIDGET(term));

    g_signal_connect(term, "child-exited",
                     G_CALLBACK(on_terminal_child_exited), app);

    /* tab label with close button */
    int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(app->term_notebook)) + 1;
    char title[32];
    snprintf(title, sizeof(title), "Terminal %d", n);

    GtkWidget *label_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    GtkWidget *label = gtk_label_new(title);
    gtk_box_append(GTK_BOX(label_box), label);

    GtkWidget *close_btn = gtk_button_new_from_icon_name("window-close-symbolic");
    gtk_widget_add_css_class(close_btn, "flat");
    gtk_widget_add_css_class(close_btn, "tab-close-btn");
    gtk_box_append(GTK_BOX(label_box), close_btn);

    g_object_set_data(G_OBJECT(close_btn), "ed-app", app);
    g_object_set_data(G_OBJECT(close_btn), "ed-scrolled", scrolled);
    g_signal_connect(close_btn, "clicked", G_CALLBACK(on_term_tab_close), NULL);

    gtk_notebook_append_page(GTK_NOTEBOOK(app->term_notebook),
                             scrolled, label_box);
    gtk_notebook_set_tab_reorderable(GTK_NOTEBOOK(app->term_notebook),
                                     scrolled, TRUE);
    int page = gtk_notebook_get_n_pages(GTK_NOTEBOOK(app->term_notebook)) - 1;
    gtk_notebook_set_current_page(GTK_NOTEBOOK(app->term_notebook), page);

    spawn_local_shell_in(app, term);
}

/* ── Build ─────────────────────────────────────────────────────────── */

static void on_add_terminal_clicked(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    add_terminal_tab((EdApp *)data);
}

void build_terminal(EdApp *app)
{
    app->term_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(app->term_box, "term-panel");

    /* header with "+" button */
    GtkWidget *header = make_panel_header("Terminal", &app->term_header_label);
    GtkWidget *add_btn = gtk_button_new_from_icon_name("list-add-symbolic");
    gtk_widget_add_css_class(add_btn, "flat");
    gtk_widget_add_css_class(add_btn, "tab-close-btn");
    gtk_widget_set_margin_end(add_btn, 8);
    gtk_widget_set_halign(add_btn, GTK_ALIGN_END);
    gtk_widget_set_hexpand(add_btn, TRUE);
    gtk_box_append(GTK_BOX(header), add_btn);
    g_signal_connect(add_btn, "clicked", G_CALLBACK(on_add_terminal_clicked), app);
    gtk_box_append(GTK_BOX(app->term_box), header);

    /* notebook for terminal tabs */
    app->term_notebook = gtk_notebook_new();
    gtk_notebook_set_scrollable(GTK_NOTEBOOK(app->term_notebook), TRUE);
    gtk_widget_set_vexpand(app->term_notebook, TRUE);
    gtk_widget_add_css_class(app->term_notebook, "term-notebook");
    gtk_box_append(GTK_BOX(app->term_box), app->term_notebook);

    add_terminal_tab(app);
}

/* ── Apply font to all terminal tabs ───────────────────────────────── */

void apply_terminal_font(EdApp *app)
{
    int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(app->term_notebook));
    for (int i = 0; i < n; i++) {
        GtkWidget *scrolled = gtk_notebook_get_nth_page(
            GTK_NOTEBOOK(app->term_notebook), i);
        GtkWidget *child = gtk_scrolled_window_get_child(
            GTK_SCROLLED_WINDOW(scrolled));
        if (child)
            apply_font_to(app, VTE_TERMINAL(child));
    }
}
