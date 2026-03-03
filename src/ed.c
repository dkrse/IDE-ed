#include <gtk/gtk.h>
#include <vte/vte.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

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

static EdFileItem *ed_file_item_new(const char *icon, const char *name,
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

/* ── Types ─────────────────────────────────────────────────────────── */

typedef struct {
    char *filepath;       /* local path or remote path */
    GtkWidget *scrolled;
    GtkTextView *view;
    GtkTextBuffer *buffer;
    GtkWidget *label_box; /* box containing icon + label */
    GtkWidget *label;
    gboolean modified;
} TabInfo;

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

    /* editor notebook */
    GtkWidget *notebook;

    /* terminal */
    GtkWidget *term_box;        /* outer box with header */
    GtkWidget *term_scrolled;
    VteTerminal *terminal;
    GtkWidget *term_header_label;

    /* ssh state */
    gboolean ssh_connected;
    char *ssh_host;
    char *ssh_user;
    int   ssh_port;
    char *ssh_ctl_path;  /* ControlMaster socket path */

    /* editor font */
    int font_size;

    /* tabs */
    GArray *tabs;
} EdApp;

/* ── Forward declarations ──────────────────────────────────────────── */

static void     populate_file_store(EdApp *app, const char *dirpath,
                                    GListStore *store);
static void     populate_file_store_remote(EdApp *app, const char *dirpath,
                                           GListStore *store);
static void     open_file_in_tab(EdApp *app, const char *filepath);
static void     open_remote_file_in_tab(EdApp *app, const char *filepath);
static void     save_current_tab(EdApp *app);
static void     close_current_tab(EdApp *app);
static TabInfo *get_current_tab(EdApp *app);
static void     update_tab_label(TabInfo *tab);
static void     spawn_local_shell(EdApp *app);
static void     spawn_ssh_session(EdApp *app);
static void     show_ssh_dialog(EdApp *app);
static void     refresh_file_browser(EdApp *app);

/* ── SSH helpers ───────────────────────────────────────────────────── */

/* Build an ssh command that reuses the ControlMaster socket */
static char *ssh_build_cmd(EdApp *app, const char *remote_cmd)
{
    return g_strdup_printf(
        "ssh -o ControlPath=%s -p %d %s@%s -- %s",
        app->ssh_ctl_path, app->ssh_port, app->ssh_user, app->ssh_host,
        remote_cmd);
}

/* Run a remote command, return stdout (caller frees). NULL on error. */
static char *ssh_run(EdApp *app, const char *remote_cmd)
{
    char *cmd = ssh_build_cmd(app, remote_cmd);
    char *out = NULL;
    GError *err = NULL;
    int status = 0;

    if (!g_spawn_command_line_sync(cmd, &out, NULL, &status, &err)) {
        g_warning("ssh_run failed: %s", err->message);
        g_error_free(err);
        g_free(cmd);
        return NULL;
    }
    g_free(cmd);

    if (status != 0) {
        g_free(out);
        return NULL;
    }
    return out;
}

/*
 * Poll for the ControlMaster socket to appear.
 * Once SSH authenticates in VTE, the socket is created and we can
 * use it for file operations.
 */
static gboolean poll_ssh_master_ready(gpointer data)
{
    EdApp *app = data;
    if (!app->ssh_ctl_path || !app->ssh_connected)
        return G_SOURCE_REMOVE;

    if (g_file_test(app->ssh_ctl_path, G_FILE_TEST_EXISTS)) {
        refresh_file_browser(app);
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;  /* keep polling */
}

/* Stop the ControlMaster */
static void ssh_stop_master(EdApp *app)
{
    if (!app->ssh_ctl_path) return;

    char *cmd = g_strdup_printf(
        "ssh -o ControlPath=%s -O exit %s@%s 2>/dev/null",
        app->ssh_ctl_path, app->ssh_user, app->ssh_host);
    (void)system(cmd);
    g_free(cmd);

    g_free(app->ssh_ctl_path);
    app->ssh_ctl_path = NULL;
}

/* ── Helpers ───────────────────────────────────────────────────────── */

static TabInfo *get_tab(EdApp *app, int index)
{
    if (index < 0 || (guint)index >= app->tabs->len)
        return NULL;
    return &g_array_index(app->tabs, TabInfo, index);
}

static TabInfo *get_current_tab(EdApp *app)
{
    int page = gtk_notebook_get_current_page(GTK_NOTEBOOK(app->notebook));
    return get_tab(app, page);
}

static void update_tab_label(TabInfo *tab)
{
    const char *name = tab->filepath
        ? g_path_get_basename(tab->filepath)
        : "untitled";
    char buf[256];
    snprintf(buf, sizeof(buf), "%s%s", tab->modified ? "● " : "", name);
    gtk_label_set_text(GTK_LABEL(tab->label), buf);
}

static void on_buffer_changed(GtkTextBuffer *buffer G_GNUC_UNUSED,
                              gpointer data)
{
    TabInfo *tab = data;
    if (!tab->modified) {
        tab->modified = TRUE;
        update_tab_label(tab);
    }
}

/* ── Tab management ────────────────────────────────────────────────── */

static int add_new_tab(EdApp *app, const char *filepath)
{
    TabInfo tab = {0};
    tab.filepath = filepath ? g_strdup(filepath) : NULL;
    tab.modified = FALSE;

    tab.scrolled = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(tab.scrolled),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(tab.scrolled, TRUE);
    gtk_widget_set_hexpand(tab.scrolled, TRUE);

    tab.view = GTK_TEXT_VIEW(gtk_text_view_new());
    gtk_text_view_set_monospace(tab.view, TRUE);
    gtk_text_view_set_left_margin(tab.view, 8);
    gtk_text_view_set_right_margin(tab.view, 8);
    gtk_text_view_set_top_margin(tab.view, 6);
    gtk_text_view_set_bottom_margin(tab.view, 6);
    gtk_text_view_set_wrap_mode(tab.view, GTK_WRAP_NONE);
    tab.buffer = gtk_text_view_get_buffer(tab.view);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(tab.scrolled),
                                  GTK_WIDGET(tab.view));

    /* tab label */
    const char *basename = filepath ? g_path_get_basename(filepath) : "untitled";
    tab.label_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    tab.label = gtk_label_new(basename);
    gtk_widget_add_css_class(tab.label, "tab-label");
    gtk_box_append(GTK_BOX(tab.label_box), tab.label);

    g_array_append_val(app->tabs, tab);
    int index = app->tabs->len - 1;

    TabInfo *stored = &g_array_index(app->tabs, TabInfo, index);
    g_signal_connect(stored->buffer, "changed",
                     G_CALLBACK(on_buffer_changed), stored);

    gtk_notebook_append_page(GTK_NOTEBOOK(app->notebook),
                             tab.scrolled, tab.label_box);
    gtk_notebook_set_tab_reorderable(GTK_NOTEBOOK(app->notebook),
                                     tab.scrolled, TRUE);
    gtk_notebook_set_current_page(GTK_NOTEBOOK(app->notebook), index);
    return index;
}

static void close_current_tab(EdApp *app)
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

static void open_file_in_tab(EdApp *app, const char *filepath)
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
    gtk_text_buffer_set_text(tab->buffer, contents, -1);
    tab->modified = FALSE;
    update_tab_label(tab);
    g_free(contents);
}

static void open_remote_file_in_tab(EdApp *app, const char *filepath)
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
    gtk_text_buffer_set_text(tab->buffer, contents, -1);
    tab->modified = FALSE;
    update_tab_label(tab);
    g_free(contents);
}

static void save_current_tab(EdApp *app)
{
    TabInfo *tab = get_current_tab(app);
    if (!tab) return;

    if (!tab->filepath) {
        g_message("No filepath set");
        return;
    }

    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(tab->buffer, &start, &end);
    char *text = gtk_text_buffer_get_text(tab->buffer, &start, &end, FALSE);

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

/* ── File Browser ──────────────────────────────────────────────────── */

static int cmp_file_items(gconstpointer a, gconstpointer b,
                          gpointer data G_GNUC_UNUSED)
{
    EdFileItem *ia = ED_FILE_ITEM((gpointer)a);
    EdFileItem *ib = ED_FILE_ITEM((gpointer)b);

    if (ia->is_dir && !ib->is_dir) return -1;
    if (!ia->is_dir && ib->is_dir) return 1;
    return g_ascii_strcasecmp(ia->name ? ia->name : "",
                              ib->name ? ib->name : "");
}

static void populate_file_store(EdApp *app G_GNUC_UNUSED, const char *dirpath,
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

static void populate_file_store_remote(EdApp *app, const char *dirpath,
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

static void on_file_tree_activate(GtkListView *list_view G_GNUC_UNUSED,
                                  guint position, gpointer data)
{
    EdApp *app = data;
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

static void refresh_file_browser(EdApp *app)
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

/* ── Terminal ──────────────────────────────────────────────────────── */

static void on_terminal_child_exited(VteTerminal *term G_GNUC_UNUSED,
                                     int status G_GNUC_UNUSED,
                                     gpointer data)
{
    EdApp *app = data;
    if (app->ssh_connected) {
        /* SSH session ended — disconnect and go back to local */
        app->ssh_connected = FALSE;
        g_free(app->ssh_host); app->ssh_host = NULL;
        g_free(app->ssh_user); app->ssh_user = NULL;
        g_free(app->ssh_ctl_path); app->ssh_ctl_path = NULL;
        refresh_file_browser(app);
    }
    spawn_local_shell(app);
}

static void spawn_local_shell(EdApp *app)
{
    const char *shell = g_getenv("SHELL");
    if (!shell) shell = "/bin/bash";

    const char *argv[] = { shell, NULL };
    vte_terminal_spawn_async(
        app->terminal, VTE_PTY_DEFAULT, NULL,
        (char **)argv, NULL, G_SPAWN_DEFAULT,
        NULL, NULL, NULL, -1, NULL, NULL, NULL);

    gtk_label_set_text(GTK_LABEL(app->term_header_label), "Terminal");
}

static void spawn_ssh_session(EdApp *app)
{
    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", app->ssh_port);

    char *userhost = g_strdup_printf("%s@%s", app->ssh_user, app->ssh_host);
    char *ctl_path_opt = g_strdup_printf("ControlPath=%s", app->ssh_ctl_path);

    const char *argv[] = {
        "ssh", "-M",
        "-o", ctl_path_opt,
        "-o", "ServerAliveInterval=30",
        "-p", port_str,
        userhost, NULL
    };

    vte_terminal_spawn_async(
        app->terminal, VTE_PTY_DEFAULT, NULL,
        (char **)argv, NULL, G_SPAWN_SEARCH_PATH,
        NULL, NULL, NULL, -1, NULL, NULL, NULL);

    char *title = g_strdup_printf("Terminal — %s", userhost);
    gtk_label_set_text(GTK_LABEL(app->term_header_label), title);
    g_free(title);
    g_free(userhost);
    g_free(ctl_path_opt);
}

/* ── SSH Dialog (plain GtkWindow) ──────────────────────────────────── */

typedef struct {
    GtkWidget *dialog;
    GtkWidget *entry_host;
    GtkWidget *entry_port;
    GtkWidget *entry_user;
    EdApp *app;
} SshDialog;

static void on_ssh_connect_clicked(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    SshDialog *sd = data;
    const char *host = gtk_editable_get_text(GTK_EDITABLE(sd->entry_host));
    const char *port = gtk_editable_get_text(GTK_EDITABLE(sd->entry_port));
    const char *user = gtk_editable_get_text(GTK_EDITABLE(sd->entry_user));

    if (host[0] && user[0]) {
        g_free(sd->app->ssh_host);
        g_free(sd->app->ssh_user);
        g_free(sd->app->ssh_ctl_path);
        sd->app->ssh_host = g_strdup(host);
        sd->app->ssh_user = g_strdup(user);
        sd->app->ssh_port = atoi(port);
        if (sd->app->ssh_port <= 0) sd->app->ssh_port = 22;
        sd->app->ssh_ctl_path = g_strdup_printf(
            "/tmp/ed-ssh-%d", getpid());
        sd->app->ssh_connected = TRUE;

        vte_terminal_reset(sd->app->terminal, TRUE, TRUE);
        spawn_ssh_session(sd->app);

        g_timeout_add(500, poll_ssh_master_ready, sd->app);
    }
    gtk_window_destroy(GTK_WINDOW(sd->dialog));
    g_free(sd);
}

static void on_ssh_cancel_clicked(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    SshDialog *sd = data;
    gtk_window_destroy(GTK_WINDOW(sd->dialog));
    g_free(sd);
}

static void show_ssh_dialog(EdApp *app)
{
    GtkWidget *dialog = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(dialog), "SSH Connect");
    gtk_window_set_transient_for(GTK_WINDOW(dialog), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dialog), 360, -1);
    gtk_window_set_resizable(GTK_WINDOW(dialog), FALSE);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_start(vbox, 16);
    gtk_widget_set_margin_end(vbox, 16);
    gtk_widget_set_margin_top(vbox, 16);
    gtk_widget_set_margin_bottom(vbox, 16);

    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 12);

    GtkWidget *lbl_host = gtk_label_new("Host");
    GtkWidget *lbl_port = gtk_label_new("Port");
    GtkWidget *lbl_user = gtk_label_new("User");
    gtk_widget_set_halign(lbl_host, GTK_ALIGN_END);
    gtk_widget_set_halign(lbl_port, GTK_ALIGN_END);
    gtk_widget_set_halign(lbl_user, GTK_ALIGN_END);
    gtk_widget_add_css_class(lbl_host, "dim-label");
    gtk_widget_add_css_class(lbl_port, "dim-label");
    gtk_widget_add_css_class(lbl_user, "dim-label");

    GtkWidget *entry_host = gtk_entry_new();
    GtkWidget *entry_port = gtk_entry_new();
    GtkWidget *entry_user = gtk_entry_new();

    gtk_entry_set_placeholder_text(GTK_ENTRY(entry_host), "hostname or IP");
    gtk_editable_set_text(GTK_EDITABLE(entry_port), "22");
    const char *user = g_get_user_name();
    if (user) gtk_editable_set_text(GTK_EDITABLE(entry_user), user);

    gtk_widget_set_hexpand(entry_host, TRUE);
    gtk_widget_set_hexpand(entry_user, TRUE);

    gtk_grid_attach(GTK_GRID(grid), lbl_host,   0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), entry_host,  1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), lbl_port,   0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), entry_port,  1, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), lbl_user,   0, 2, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), entry_user,  1, 2, 1, 1);

    gtk_box_append(GTK_BOX(vbox), grid);

    /* buttons */
    GtkWidget *btn_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(btn_box, GTK_ALIGN_END);

    GtkWidget *btn_cancel = gtk_button_new_with_label("Cancel");
    GtkWidget *btn_connect = gtk_button_new_with_label("Connect");
    gtk_widget_add_css_class(btn_connect, "suggested-action");

    gtk_box_append(GTK_BOX(btn_box), btn_cancel);
    gtk_box_append(GTK_BOX(btn_box), btn_connect);
    gtk_box_append(GTK_BOX(vbox), btn_box);

    gtk_window_set_child(GTK_WINDOW(dialog), vbox);

    SshDialog *sd = g_new0(SshDialog, 1);
    sd->dialog = dialog;
    sd->entry_host = entry_host;
    sd->entry_port = entry_port;
    sd->entry_user = entry_user;
    sd->app = app;

    g_signal_connect(btn_connect, "clicked",
                     G_CALLBACK(on_ssh_connect_clicked), sd);
    g_signal_connect(btn_cancel, "clicked",
                     G_CALLBACK(on_ssh_cancel_clicked), sd);

    gtk_window_present(GTK_WINDOW(dialog));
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

static void on_ssh_connect_btn(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    show_ssh_dialog((EdApp *)data);
}

static void on_disconnect_ssh(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    EdApp *app = data;
    if (!app->ssh_connected) return;

    ssh_stop_master(app);
    app->ssh_connected = FALSE;
    g_free(app->ssh_host); app->ssh_host = NULL;
    g_free(app->ssh_user); app->ssh_user = NULL;

    vte_terminal_reset(app->terminal, TRUE, TRUE);
    spawn_local_shell(app);
    refresh_file_browser(app);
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

static void open_file_dialog(EdApp *app)
{
    GtkFileDialog *dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Open File");
    gtk_file_dialog_open(dialog, GTK_WINDOW(app->window), NULL,
                         on_file_dialog_open_finish, app);
    g_object_unref(dialog);
}

/* ── Font zoom ─────────────────────────────────────────────────────── */

static void apply_editor_font_size(EdApp *app)
{
    static GtkCssProvider *font_css = NULL;
    if (!font_css) {
        font_css = gtk_css_provider_new();
        gtk_style_context_add_provider_for_display(
            gdk_display_get_default(),
            GTK_STYLE_PROVIDER(font_css),
            GTK_STYLE_PROVIDER_PRIORITY_USER);
    }
    char css_buf[128];
    snprintf(css_buf, sizeof(css_buf),
             "textview { font-size: %dpt; }", app->font_size);
    gtk_css_provider_load_from_string(font_css, css_buf);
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
        if (app->font_size < 72) {
            app->font_size++;
            apply_editor_font_size(app);
        }
        return TRUE;
    case GDK_KEY_minus:
        if (app->font_size > 6) {
            app->font_size--;
            apply_editor_font_size(app);
        }
        return TRUE;
    default:
        return FALSE;
    }
}

/* ── Build UI ──────────────────────────────────────────────────────── */

static GtkWidget *make_panel_header(const char *title, GtkWidget **out_label)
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

static void build_toolbar(EdApp *app, GtkWidget *box)
{
    GtkWidget *toolbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_add_css_class(toolbar, "toolbar");
    gtk_widget_set_margin_start(toolbar, 8);
    gtk_widget_set_margin_end(toolbar, 8);
    gtk_widget_set_margin_top(toolbar, 4);
    gtk_widget_set_margin_bottom(toolbar, 4);

    GtkWidget *btn_files = gtk_button_new_with_label("Files");
    GtkWidget *btn_term  = gtk_button_new_with_label("Terminal");
    GtkWidget *btn_ssh   = gtk_button_new_with_label("SSH");
    GtkWidget *btn_disc  = gtk_button_new_with_label("Disconnect");

    gtk_widget_add_css_class(btn_files, "flat");
    gtk_widget_add_css_class(btn_term,  "flat");
    gtk_widget_add_css_class(btn_ssh,   "flat");
    gtk_widget_add_css_class(btn_disc,  "flat");

    g_signal_connect(btn_files, "clicked", G_CALLBACK(on_toggle_files), app);
    g_signal_connect(btn_term,  "clicked", G_CALLBACK(on_toggle_terminal), app);
    g_signal_connect(btn_ssh,   "clicked", G_CALLBACK(on_ssh_connect_btn), app);
    g_signal_connect(btn_disc,  "clicked", G_CALLBACK(on_disconnect_ssh), app);

    /* spacer pushes ssh buttons to the right */
    GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(spacer, TRUE);

    gtk_box_append(GTK_BOX(toolbar), btn_files);
    gtk_box_append(GTK_BOX(toolbar), btn_term);
    gtk_box_append(GTK_BOX(toolbar), spacer);
    gtk_box_append(GTK_BOX(toolbar), btn_ssh);
    gtk_box_append(GTK_BOX(toolbar), btn_disc);

    gtk_box_append(GTK_BOX(box), toolbar);
}

static void build_file_browser(EdApp *app)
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

    g_signal_connect(app->file_tree, "activate",
                     G_CALLBACK(on_file_tree_activate), app);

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

static void build_editor(EdApp *app)
{
    app->notebook = gtk_notebook_new();
    gtk_notebook_set_scrollable(GTK_NOTEBOOK(app->notebook), TRUE);
    gtk_widget_set_vexpand(app->notebook, TRUE);
    gtk_widget_set_hexpand(app->notebook, TRUE);
    gtk_widget_add_css_class(app->notebook, "editor-notebook");

    add_new_tab(app, NULL);
}

static void build_terminal(EdApp *app)
{
    app->term_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(app->term_box, "term-panel");

    GtkWidget *header = make_panel_header("Terminal", &app->term_header_label);
    gtk_box_append(GTK_BOX(app->term_box), header);

    app->terminal = VTE_TERMINAL(vte_terminal_new());
    vte_terminal_set_scroll_on_output(app->terminal, TRUE);
    vte_terminal_set_scrollback_lines(app->terminal, 10000);

    PangoFontDescription *font =
        pango_font_description_from_string("Monospace 11");
    vte_terminal_set_font(app->terminal, font);
    pango_font_description_free(font);

    /* Zed-like terminal colors */
    GdkRGBA bg = {0.157, 0.173, 0.200, 1.0};  /* #282c33 */
    GdkRGBA fg = {0.863, 0.878, 0.898, 1.0};  /* #dce0e5 */
    GdkRGBA palette[16] = {
        {0.157, 0.173, 0.200, 1.0},  /* black:    #282c34 */
        {0.878, 0.424, 0.459, 1.0},  /* red:      #e06c75 */
        {0.596, 0.765, 0.475, 1.0},  /* green:    #98c379 */
        {0.898, 0.753, 0.482, 1.0},  /* yellow:   #e5c07b */
        {0.380, 0.686, 0.937, 1.0},  /* blue:     #61afef */
        {0.776, 0.471, 0.867, 1.0},  /* magenta:  #c678dd */
        {0.337, 0.714, 0.761, 1.0},  /* cyan:     #56b6c2 */
        {0.671, 0.698, 0.749, 1.0},  /* white:    #abb2bf */
        {0.388, 0.427, 0.514, 1.0},  /* br black: #636d83 */
        {0.918, 0.522, 0.545, 1.0},  /* br red:   #ea858b */
        {0.667, 0.835, 0.506, 1.0},  /* br green: #aad581 */
        {1.000, 0.847, 0.522, 1.0},  /* br yello: #ffd885 */
        {0.522, 0.757, 1.000, 1.0},  /* br blue:  #85c1ff */
        {0.827, 0.596, 0.922, 1.0},  /* br magen: #d398eb */
        {0.431, 0.835, 0.871, 1.0},  /* br cyan:  #6ed5de */
        {0.980, 0.980, 0.980, 1.0},  /* br white: #fafafa */
    };
    vte_terminal_set_colors(app->terminal, &fg, &bg, palette, 16);

    app->term_scrolled = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(app->term_scrolled),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(app->term_scrolled, TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(app->term_scrolled),
                                  GTK_WIDGET(app->terminal));
    gtk_box_append(GTK_BOX(app->term_box), app->term_scrolled);

    g_signal_connect(app->terminal, "child-exited",
                     G_CALLBACK(on_terminal_child_exited), app);

    spawn_local_shell(app);
}

/* ── CSS — Zed One Dark inspired ───────────────────────────────────── */

static void load_css(void)
{
    GtkCssProvider *css = gtk_css_provider_new();
    static const char *css_data =
        /* -- base window -- */
        "window {"
        "  background-color: #282c33;"
        "  color: #dce0e5;"
        "}"

        /* -- toolbar -- */
        ".toolbar {"
        "  background-color: #282c33;"
        "  border-bottom: 1px solid #464b57;"
        "}"
        ".toolbar button {"
        "  color: #a9afbc;"
        "  padding: 4px 10px;"
        "  min-height: 0;"
        "  border-radius: 4px;"
        "}"
        ".toolbar button:hover {"
        "  color: #dce0e5;"
        "  background-color: #3b414d;"
        "}"

        /* -- panel headers -- */
        ".panel-header {"
        "  background-color: #2f343e;"
        "  border-bottom: 1px solid #464b57;"
        "  min-height: 32px;"
        "}"
        ".panel-header-label {"
        "  color: #a9afbc;"
        "  font-size: 12px;"
        "  font-weight: 600;"
        "  text-transform: uppercase;"
        "  letter-spacing: 0.5px;"
        "}"

        /* -- file panel -- */
        ".file-panel {"
        "  background-color: #282c33;"
        "  border-right: 1px solid #464b57;"
        "}"

        /* -- file tree (GtkListView) -- */
        ".file-tree {"
        "  background-color: #282c33;"
        "  color: #a9afbc;"
        "  font-size: 13px;"
        "}"
        "listview.file-tree > row:selected {"
        "  background-color: #3b414d;"
        "  color: #dce0e5;"
        "}"
        "listview.file-tree > row:hover {"
        "  background-color: #2f343e;"
        "}"

        /* -- editor notebook -- */
        ".editor-notebook header {"
        "  background-color: #282c33;"
        "  border-bottom: 1px solid #464b57;"
        "}"
        ".editor-notebook header tab {"
        "  background-color: #282c33;"
        "  color: #a9afbc;"
        "  padding: 4px 12px;"
        "  border: none;"
        "  border-bottom: 2px solid transparent;"
        "  min-height: 28px;"
        "}"
        ".editor-notebook header tab:checked {"
        "  background-color: #2f343e;"
        "  color: #dce0e5;"
        "  border-bottom: 2px solid #74ade8;"
        "}"
        ".editor-notebook header tab:hover {"
        "  background-color: #2f343e;"
        "  color: #dce0e5;"
        "}"
        ".editor-notebook stack {"
        "  background-color: #282c33;"
        "}"

        /* -- text editor -- */
        "textview {"
        "  background-color: #282c33;"
        "  color: #dce0e5;"
        "  font-size: 15px;"
        "}"
        "textview text {"
        "  background-color: #282c33;"
        "  color: #dce0e5;"
        "  caret-color: #74ade8;"
        "}"
        "textview text selection {"
        "  background-color: #3e4451;"
        "  color: #dce0e5;"
        "}"

        /* -- terminal panel -- */
        ".term-panel {"
        "  background-color: #282c33;"
        "  border-top: 1px solid #464b57;"
        "}"

        /* -- scrollbars -- */
        "scrollbar slider {"
        "  background-color: #464b57;"
        "  border-radius: 4px;"
        "  min-width: 6px;"
        "  min-height: 6px;"
        "}"
        "scrollbar slider:hover {"
        "  background-color: #5c6370;"
        "}"
        "scrollbar {"
        "  background-color: transparent;"
        "}"

        /* -- paned separator -- */
        "paned > separator {"
        "  background-color: #464b57;"
        "  min-width: 1px;"
        "  min-height: 1px;"
        "}"

        /* -- dialog window -- */
        "window {"
        "  background-color: #2f343e;"
        "  color: #dce0e5;"
        "}"
        "entry {"
        "  background-color: #282c33;"
        "  color: #dce0e5;"
        "  border: 1px solid #464b57;"
        "  border-radius: 4px;"
        "  padding: 4px 8px;"
        "  min-height: 24px;"
        "}"
        "entry:focus-within {"
        "  border-color: #47679e;"
        "}"
        ;

    gtk_css_provider_load_from_string(css, css_data);
    gtk_style_context_add_provider_for_display(
        gdk_display_get_default(),
        GTK_STYLE_PROVIDER(css),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);
}

/* ── Activate ──────────────────────────────────────────────────────── */

static void activate(GtkApplication *gtkapp, gpointer data)
{
    EdApp *app = data;
    app->app = gtkapp;

    load_css();

    app->window = gtk_application_window_new(gtkapp);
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

    gtk_window_present(GTK_WINDOW(app->window));
}

/* ── Main ──────────────────────────────────────────────────────────── */

int main(int argc, char *argv[])
{
    EdApp app = {0};
    app.tabs = g_array_new(FALSE, TRUE, sizeof(TabInfo));
    app.ssh_port = 22;
    app.font_size = 15;

    GtkApplication *gtkapp = gtk_application_new("com.ed.ide",
                                                  G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(gtkapp, "activate", G_CALLBACK(activate), &app);

    int status = g_application_run(G_APPLICATION(gtkapp), argc, argv);

    if (app.ssh_connected)
        ssh_stop_master(&app);

    for (guint i = 0; i < app.tabs->len; i++) {
        TabInfo *t = &g_array_index(app.tabs, TabInfo, i);
        g_free(t->filepath);
    }
    g_array_free(app.tabs, TRUE);
    g_free(app.ssh_host);
    g_free(app.ssh_user);
    g_free(app.ssh_ctl_path);
    g_object_unref(gtkapp);

    return status;
}
