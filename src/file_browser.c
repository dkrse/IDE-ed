#include "ed.h"

/* ── EdFileItem GObject implementation ─────────────────────────────── */

G_DEFINE_TYPE(EdFileItem, ed_file_item, G_TYPE_OBJECT)

static void ed_file_item_finalize(GObject *obj)
{
    EdFileItem *item = ED_FILE_ITEM(obj);
    g_free(item->icon);
    g_free(item->name);
    g_free(item->path);
    g_clear_object(&item->children);
    G_OBJECT_CLASS(ed_file_item_parent_class)->finalize(obj);
}

static void ed_file_item_class_init(EdFileItemClass *klass)
{
    G_OBJECT_CLASS(klass)->finalize = ed_file_item_finalize;
}

static void ed_file_item_init(EdFileItem *self G_GNUC_UNUSED) {}

EdFileItem *ed_file_item_new(const char *icon, const char *name,
                             const char *path, gboolean is_dir)
{
    EdFileItem *item = g_object_new(ED_TYPE_FILE_ITEM, NULL);
    item->icon = g_strdup(icon);
    item->name = g_strdup(name);
    item->path = g_strdup(path);
    item->is_dir = is_dir;
    item->loaded = FALSE;
    item->children = NULL;
    return item;
}

/* ── File browser helpers ──────────────────────────────────────────── */

int cmp_file_items(gconstpointer a, gconstpointer b,
                   gpointer data G_GNUC_UNUSED)
{
    EdFileItem *ia = ED_FILE_ITEM((gpointer)a);
    EdFileItem *ib = ED_FILE_ITEM((gpointer)b);

    if (ia->is_dir && !ib->is_dir) return -1;
    if (!ia->is_dir && ib->is_dir) return 1;
    return g_ascii_strcasecmp(ia->name ? ia->name : "",
                              ib->name ? ib->name : "");
}

void populate_file_store(EdApp *app G_GNUC_UNUSED, const char *dirpath,
                         GListStore *store)
{
    GDir *dir = g_dir_open(dirpath, 0, NULL);
    if (!dir) return;

    const char *name;
    while ((name = g_dir_read_name(dir)) != NULL) {
        if (name[0] == '.') continue;

        char *fullpath = g_build_filename(dirpath, name, NULL);
        gboolean is_dir = g_file_test(fullpath, G_FILE_TEST_IS_DIR);

        EdFileItem *item = ed_file_item_new(
            is_dir ? "folder-symbolic" : NULL,
            name, fullpath, is_dir);
        g_list_store_append(store, item);
        g_object_unref(item);
        g_free(fullpath);
    }
    g_dir_close(dir);

    g_list_store_sort(store, cmp_file_items, NULL);
}

void populate_file_store_remote(EdApp *app, const char *dirpath,
                                GListStore *store)
{
    char *remote_cmd = g_strdup_printf(
        "cd %s && pwd && echo '---' && ls -1pA", dirpath);
    char *output = ssh_run(app, remote_cmd);
    g_free(remote_cmd);
    if (!output) return;

    char *resolved_dir = NULL;
    char **lines = g_strsplit(output, "\n", -1);
    int listing_start = 0;

    for (int i = 0; lines[i]; i++) {
        if (strcmp(lines[i], "---") == 0) {
            listing_start = i + 1;
            break;
        }
        if (i == 0 && lines[i][0])
            resolved_dir = g_strdup(lines[i]);
    }

    if (!resolved_dir) {
        g_strfreev(lines);
        g_free(output);
        return;
    }

    for (int i = listing_start; lines[i] && lines[i][0]; i++) {
        char *entry = lines[i];
        gboolean is_dir = FALSE;
        size_t len = strlen(entry);
        if (len > 0 && entry[len - 1] == '/') {
            is_dir = TRUE;
            entry[len - 1] = '\0';
        }

        if (entry[0] == '.' || entry[0] == '\0') continue;

        char *fullpath = g_strdup_printf("%s/%s", resolved_dir, entry);

        EdFileItem *item = ed_file_item_new(
            is_dir ? "folder-symbolic" : NULL,
            entry, fullpath, is_dir);
        g_list_store_append(store, item);
        g_object_unref(item);
        g_free(fullpath);
    }

    g_list_store_sort(store, cmp_file_items, NULL);
    g_free(resolved_dir);
    g_strfreev(lines);
    g_free(output);
}

/* Create children model callback for GtkTreeListModel */
static GListModel *create_children_model(gpointer item_ptr, gpointer data)
{
    EdFileItem *item = ED_FILE_ITEM(item_ptr);
    EdApp *app = data;

    if (!item->is_dir)
        return NULL;

    if (!item->children)
        item->children = g_list_store_new(ED_TYPE_FILE_ITEM);

    if (!item->loaded) {
        if (app->ssh_connected)
            populate_file_store_remote(app, item->path, item->children);
        else
            populate_file_store(app, item->path, item->children);
        item->loaded = TRUE;
    }

    return G_LIST_MODEL(g_object_ref(item->children));
}

/* Helper: act on the item at given position */
static void file_tree_act_on(EdApp *app, guint position)
{
    GtkTreeListRow *row = g_list_model_get_item(
        G_LIST_MODEL(gtk_list_view_get_model(GTK_LIST_VIEW(app->file_tree))),
        position);
    if (!row) return;

    EdFileItem *item = gtk_tree_list_row_get_item(row);
    if (!item) {
        g_object_unref(row);
        return;
    }

    if (item->is_dir) {
        gtk_tree_list_row_set_expanded(row,
            !gtk_tree_list_row_get_expanded(row));
    } else if (item->path && item->path[0]) {
        if (app->ssh_connected)
            open_remote_file_in_tab(app, item->path);
        else
            open_file_in_tab(app, item->path);
    }

    g_object_unref(item);
    g_object_unref(row);
}

/* Enter key activates the selected item */
static void on_file_tree_activate(GtkListView *list_view G_GNUC_UNUSED,
                                  guint position, gpointer data)
{
    file_tree_act_on((EdApp *)data, position);
}

/* Single click activates the clicked item */
static void on_file_tree_click(GtkGestureClick *gesture G_GNUC_UNUSED,
                               int n_press G_GNUC_UNUSED,
                               double x, double y, gpointer data)
{
    EdApp *app = data;

    /* Find which row was clicked by picking the widget at that point */
    GtkSelectionModel *model = gtk_list_view_get_model(
        GTK_LIST_VIEW(app->file_tree));
    guint selected = gtk_single_selection_get_selected(
        GTK_SINGLE_SELECTION(model));
    if (selected == GTK_INVALID_LIST_POSITION)
        return;

    (void)x; (void)y;
    file_tree_act_on(app, selected);
}

static void on_factory_setup(GtkSignalListItemFactory *factory G_GNUC_UNUSED,
                             GtkListItem *list_item,
                             gpointer data G_GNUC_UNUSED)
{
    GtkWidget *expander = gtk_tree_expander_new();
    gtk_tree_expander_set_indent_for_icon(GTK_TREE_EXPANDER(expander), TRUE);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    GtkWidget *icon = gtk_image_new();
    GtkWidget *label = gtk_label_new(NULL);
    gtk_widget_set_halign(label, GTK_ALIGN_START);

    gtk_box_append(GTK_BOX(box), icon);
    gtk_box_append(GTK_BOX(box), label);
    gtk_tree_expander_set_child(GTK_TREE_EXPANDER(expander), box);
    gtk_list_item_set_child(list_item, expander);
}

static void on_factory_bind(GtkSignalListItemFactory *factory G_GNUC_UNUSED,
                            GtkListItem *list_item,
                            gpointer data G_GNUC_UNUSED)
{
    GtkTreeListRow *row = gtk_list_item_get_item(list_item);
    EdFileItem *item = gtk_tree_list_row_get_item(row);

    GtkWidget *expander = gtk_list_item_get_child(list_item);
    gtk_tree_expander_set_list_row(GTK_TREE_EXPANDER(expander), row);

    /* Hide expander arrow for non-directory items */
    gtk_tree_expander_set_hide_expander(GTK_TREE_EXPANDER(expander),
                                        !item->is_dir);

    GtkWidget *box = gtk_tree_expander_get_child(GTK_TREE_EXPANDER(expander));
    GtkWidget *icon = gtk_widget_get_first_child(box);
    GtkWidget *label = gtk_widget_get_next_sibling(icon);

    if (item->icon)
        gtk_image_set_from_icon_name(GTK_IMAGE(icon), item->icon);
    else
        gtk_image_clear(GTK_IMAGE(icon));

    gtk_label_set_text(GTK_LABEL(label), item->name);

    g_object_unref(item);
}

static void on_factory_unbind(GtkSignalListItemFactory *factory G_GNUC_UNUSED,
                              GtkListItem *list_item,
                              gpointer data G_GNUC_UNUSED)
{
    GtkWidget *expander = gtk_list_item_get_child(list_item);
    gtk_tree_expander_set_list_row(GTK_TREE_EXPANDER(expander), NULL);
}

void refresh_file_browser(EdApp *app)
{
    g_list_store_remove_all(app->file_store);

    if (app->ssh_connected) {
        char *title = g_strdup_printf("%s@%s", app->ssh_user, app->ssh_host);
        gtk_label_set_text(GTK_LABEL(app->file_header_label), title);
        g_free(title);
        populate_file_store_remote(app, "~", app->file_store);
    } else {
        char *cwd = g_get_current_dir();
        const char *basename = g_path_get_basename(cwd);
        gtk_label_set_text(GTK_LABEL(app->file_header_label), basename);
        populate_file_store(app, cwd, app->file_store);
        g_free(cwd);
    }
}

void build_file_browser(EdApp *app)
{
    app->file_panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(app->file_panel, "file-panel");
    gtk_widget_set_size_request(app->file_panel, 220, -1);

    /* header */
    GtkWidget *header = make_panel_header("Explorer", &app->file_header_label);
    gtk_box_append(GTK_BOX(app->file_panel), header);

    /* list store of EdFileItem */
    app->file_store = g_list_store_new(ED_TYPE_FILE_ITEM);

    /* tree list model wraps the root store */
    app->tree_model = gtk_tree_list_model_new(
        G_LIST_MODEL(g_object_ref(app->file_store)),
        FALSE,  /* passthrough = FALSE */
        FALSE,  /* autoexpand = FALSE */
        create_children_model, app, NULL);

    /* selection model */
    GtkSingleSelection *selection = gtk_single_selection_new(
        G_LIST_MODEL(g_object_ref(app->tree_model)));
    gtk_single_selection_set_autoselect(selection, FALSE);

    /* factory */
    GtkListItemFactory *factory = gtk_signal_list_item_factory_new();
    g_signal_connect(factory, "setup", G_CALLBACK(on_factory_setup), NULL);
    g_signal_connect(factory, "bind", G_CALLBACK(on_factory_bind), NULL);
    g_signal_connect(factory, "unbind", G_CALLBACK(on_factory_unbind), NULL);

    /* list view */
    app->file_tree = gtk_list_view_new(GTK_SELECTION_MODEL(selection), factory);
    gtk_widget_add_css_class(app->file_tree, "file-tree");

    /* Enter key → activate */
    g_signal_connect(app->file_tree, "activate",
                     G_CALLBACK(on_file_tree_activate), app);

    /* Single click → act on selected item */
    GtkGesture *click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_PRIMARY);
    g_signal_connect(click, "released", G_CALLBACK(on_file_tree_click), app);
    gtk_widget_add_controller(app->file_tree, GTK_EVENT_CONTROLLER(click));

    app->file_scrolled = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(app->file_scrolled),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(app->file_scrolled, TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(app->file_scrolled),
                                  app->file_tree);
    gtk_box_append(GTK_BOX(app->file_panel), app->file_scrolled);

    /* set header to current dir basename */
    char *cwd = g_get_current_dir();
    gtk_label_set_text(GTK_LABEL(app->file_header_label),
                       g_path_get_basename(cwd));
    populate_file_store(app, cwd, app->file_store);
    g_free(cwd);
}

void apply_browser_font(EdApp *app)
{
    static GtkCssProvider *css = NULL;
    if (!css) {
        css = gtk_css_provider_new();
        gtk_style_context_add_provider_for_display(
            gdk_display_get_default(),
            GTK_STYLE_PROVIDER(css),
            GTK_STYLE_PROVIDER_PRIORITY_USER);
    }
    char buf[256];
    snprintf(buf, sizeof(buf),
             ".file-tree { font-family: \"%s\"; font-size: %dpt; }",
             app->browser_font, app->browser_font_size);
    gtk_css_provider_load_from_string(css, buf);
}
