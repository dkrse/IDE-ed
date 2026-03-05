#include "ed.h"
#include <errno.h>
#include <glib-unix.h>
#include <sys/inotify.h>

/* ── SSH directory load queue (max concurrent) ─────────────────────── */
#define MAX_SSH_DIR_CONCURRENT 4
static int ssh_dir_active = 0;
static GQueue ssh_dir_queue = G_QUEUE_INIT;

typedef struct {
    EdApp *app;
    EdFileItem *item; /* ref held */
    char *remote_cmd;
} SshDirJob;

static void ssh_dir_run_next(void);
static void on_queued_remote_dir_finish(GObject *source, GAsyncResult *result,
                                         gpointer data);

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

/* Synchronous populate — used only from worker thread or lazy expand */
static void populate_file_store_sync(const char *dirpath, GListStore *store)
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

/* ── Async local directory scan (avoids blocking main thread) ──────── */

typedef struct {
    char *dirpath;
    GListStore *target_store; /* store to populate on main thread */
} AsyncLocalDirCtx;

static void async_dir_scan_thread(GTask *task, gpointer source G_GNUC_UNUSED,
                                   gpointer task_data, GCancellable *cancel G_GNUC_UNUSED)
{
    AsyncLocalDirCtx *ctx = task_data;

    /* build items in a temporary store (GObjects are thread-safe for creation) */
    GListStore *tmp = g_list_store_new(ED_TYPE_FILE_ITEM);
    populate_file_store_sync(ctx->dirpath, tmp);
    g_task_return_pointer(task, tmp, g_object_unref);
}

static void on_async_dir_scan_finish(GObject *source G_GNUC_UNUSED,
                                      GAsyncResult *result, gpointer data)
{
    AsyncLocalDirCtx *ctx = data;
    GError *err = NULL;
    GListStore *tmp = g_task_propagate_pointer(G_TASK(result), &err);

    if (tmp) {
        /* transfer items to target store on main thread */
        guint n = g_list_model_get_n_items(G_LIST_MODEL(tmp));
        for (guint i = 0; i < n; i++) {
            EdFileItem *item = g_list_model_get_item(G_LIST_MODEL(tmp), i);
            g_list_store_append(ctx->target_store, item);
            g_object_unref(item);
        }
        g_object_unref(tmp);
    } else {
        g_clear_error(&err);
    }

    g_free(ctx->dirpath);
    g_free(ctx);
}

void populate_file_store(EdApp *app G_GNUC_UNUSED, const char *dirpath,
                         GListStore *store)
{
    AsyncLocalDirCtx *ctx = g_new0(AsyncLocalDirCtx, 1);
    ctx->dirpath = g_strdup(dirpath);
    ctx->target_store = store;

    GTask *task = g_task_new(NULL, NULL, on_async_dir_scan_finish, ctx);
    g_task_set_task_data(task, ctx, NULL); /* ctx freed in callback */
    g_task_run_in_thread(task, async_dir_scan_thread);
    g_object_unref(task);
}

void populate_file_store_remote(EdApp *app, const char *dirpath,
                                GListStore *store)
{
    char *q_dir = g_shell_quote(dirpath);
    char *remote_cmd = g_strdup_printf(
        "cd %s && pwd && echo '---' && ls -1pA", q_dir);
    g_free(q_dir);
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

static void parse_remote_ls_into_store(const char *output, GListStore *store);

/* ── Async remote directory expand ──────────────────────────────────── */

typedef struct {
    EdApp *app;
    EdFileItem *item; /* ref held */
} AsyncDirCtx;

static void on_remote_dir_finish(GObject *source G_GNUC_UNUSED,
                                 GAsyncResult *result, gpointer data)
{
    AsyncDirCtx *ctx = data;
    GError *err = NULL;
    char *output = ssh_run_async_finish(result, &err);

    /* remove placeholder */
    g_list_store_remove_all(ctx->item->children);

    if (!output) {
        g_warning("Remote ls failed: %s", err ? err->message : "unknown");
        g_clear_error(&err);
        goto out;
    }

    parse_remote_ls_into_store(output, ctx->item->children);
    g_free(output);

out:
    g_object_unref(ctx->item);
    g_free(ctx);
}

/* ── Queued SSH directory finish callback ──────────────────────────── */

static void on_queued_remote_dir_finish(GObject *source, GAsyncResult *result,
                                         gpointer data)
{
    ssh_dir_active--;
    /* delegate to original handler */
    on_remote_dir_finish(source, result, data);
    /* run next queued job */
    ssh_dir_run_next();
}

static void ssh_dir_run_next(void)
{
    while (ssh_dir_active < MAX_SSH_DIR_CONCURRENT &&
           !g_queue_is_empty(&ssh_dir_queue)) {
        SshDirJob *job = g_queue_pop_head(&ssh_dir_queue);

        AsyncDirCtx *ctx = g_new0(AsyncDirCtx, 1);
        ctx->app = job->app;
        ctx->item = job->item; /* transfer ref */

        ssh_dir_active++;
        ssh_run_async(job->app, job->remote_cmd,
                      on_queued_remote_dir_finish, ctx);
        g_free(job->remote_cmd);
        g_free(job);
    }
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
        item->loaded = TRUE;
        if (app->ssh_connected) {
            /* add placeholder */
            EdFileItem *ph = ed_file_item_new(NULL, "Loading…", "", FALSE);
            g_list_store_append(item->children, ph);
            g_object_unref(ph);

            char *q_path = g_shell_quote(item->path);
            char *remote_cmd = g_strdup_printf(
                "cd %s && pwd && echo '---' && ls -1pA 2>/dev/null", q_path);
            g_free(q_path);

            SshDirJob *job = g_new0(SshDirJob, 1);
            job->app = app;
            job->item = g_object_ref(item);
            job->remote_cmd = remote_cmd;
            g_queue_push_tail(&ssh_dir_queue, job);
            ssh_dir_run_next();
        } else {
            populate_file_store(app, item->path, item->children);
        }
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

static char *get_parent_dir(const char *path);
static void refresh_dir_by_path(EdApp *app, const char *dir_path);

/* ── Internal drag & drop helpers ───────────────────────────────────── */

static GdkContentProvider *on_drag_prepare(GtkDragSource *source G_GNUC_UNUSED,
                                            double x G_GNUC_UNUSED,
                                            double y G_GNUC_UNUSED,
                                            gpointer data)
{
    EdFileItem *item = data;
    if (!item->path || !item->path[0]) return NULL;
    GValue val = G_VALUE_INIT;
    g_value_init(&val, G_TYPE_STRING);
    g_value_set_string(&val, item->path);
    GdkContentProvider *provider = gdk_content_provider_new_for_value(&val);
    g_value_unset(&val);
    return provider;
}

static void on_drag_begin(GtkDragSource *source G_GNUC_UNUSED,
                           GdkDrag *drag G_GNUC_UNUSED,
                           gpointer data)
{
    EdFileItem *item = data;
    (void)item;
}

static void do_move_file(EdApp *app, const char *src_path, const char *dest_dir)
{
    char *basename = g_path_get_basename(src_path);
    char *dest_path;

    if (app->ssh_connected) {
        dest_path = g_strdup_printf("%s/%s", dest_dir, basename);
        char *q_src = g_shell_quote(src_path);
        char *q_dst = g_shell_quote(dest_path);
        char *cmd = g_strdup_printf("mv %s %s", q_src, q_dst);
        g_free(q_src);
        g_free(q_dst);
        char *out = ssh_run(app, cmd);
        g_free(cmd);
        g_free(out);
    } else {
        dest_path = g_build_filename(dest_dir, basename, NULL);
        GFile *src_f = g_file_new_for_path(src_path);
        GFile *dst_f = g_file_new_for_path(dest_path);
        g_file_move(src_f, dst_f, G_FILE_COPY_NONE, NULL, NULL, NULL, NULL);
        g_object_unref(src_f);
        g_object_unref(dst_f);
    }

    /* update open tabs */
    for (guint i = 0; i < app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(app->tabs, i);
        if (t->filepath && strcmp(t->filepath, src_path) == 0) {
            g_free(t->filepath);
            t->filepath = g_strdup(dest_path);
            update_tab_label(t);
        }
    }

    g_free(dest_path);
    g_free(basename);
}

static gboolean on_row_drop(GtkDropTarget *target G_GNUC_UNUSED,
                              const GValue *value,
                              double x G_GNUC_UNUSED,
                              double y G_GNUC_UNUSED,
                              gpointer data)
{
    EdFileItem *dest_item = g_object_get_data(G_OBJECT(target), "ed-item");
    EdApp *app = data;

    if (!dest_item || !dest_item->is_dir) return FALSE;

    if (G_VALUE_HOLDS(value, G_TYPE_STRING)) {
        const char *src_path = g_value_get_string(value);
        if (!src_path || !*src_path) return FALSE;

        /* don't move into self */
        if (g_str_has_prefix(dest_item->path, src_path)) return FALSE;

        /* don't move if already in this dir */
        char *src_parent = get_parent_dir(src_path);
        gboolean same = (strcmp(src_parent, dest_item->path) == 0);
        g_free(src_parent);
        if (same) return FALSE;

        char *src_dir = get_parent_dir(src_path);
        do_move_file(app, src_path, dest_item->path);
        refresh_dir_by_path(app, src_dir);
        refresh_dir_by_path(app, dest_item->path);
        g_free(src_dir);
        return TRUE;
    }

    return FALSE;
}

/* ── Factory callbacks ─────────────────────────────────────────────── */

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
                            gpointer data)
{
    EdApp *app = data;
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

    /* git status colouring */
    gtk_widget_remove_css_class(label, "git-modified");
    gtk_widget_remove_css_class(label, "git-untracked");
    gtk_widget_remove_css_class(label, "git-added");
    gtk_widget_remove_css_class(label, "git-deleted");
    if (app->git_statuses && item->path) {
        gpointer val = g_hash_table_lookup(app->git_statuses, item->path);
        if (val) {
            char st = (char)GPOINTER_TO_INT(val);
            if (st == 'M')      gtk_widget_add_css_class(label, "git-modified");
            else if (st == '?') gtk_widget_add_css_class(label, "git-untracked");
            else if (st == 'A') gtk_widget_add_css_class(label, "git-added");
            else if (st == 'D') gtk_widget_add_css_class(label, "git-deleted");
        }
    }

    /* drag source — any item can be dragged */
    if (item->path && item->path[0]) {
        GtkDragSource *drag = gtk_drag_source_new();
        gtk_drag_source_set_actions(drag, GDK_ACTION_MOVE);
        g_object_set_data_full(G_OBJECT(drag), "ed-item",
                               g_object_ref(item), g_object_unref);
        g_signal_connect(drag, "prepare", G_CALLBACK(on_drag_prepare),
                         g_object_get_data(G_OBJECT(drag), "ed-item"));
        g_signal_connect(drag, "drag-begin", G_CALLBACK(on_drag_begin),
                         g_object_get_data(G_OBJECT(drag), "ed-item"));
        gtk_widget_add_controller(box, GTK_EVENT_CONTROLLER(drag));
        g_object_set_data(G_OBJECT(box), "ed-drag", drag);
    }

    /* drop target — only directories accept drops */
    if (item->is_dir) {
        GtkDropTarget *drop = gtk_drop_target_new(G_TYPE_STRING, GDK_ACTION_MOVE);
        g_object_set_data_full(G_OBJECT(drop), "ed-item",
                               g_object_ref(item), g_object_unref);
        g_signal_connect(drop, "drop", G_CALLBACK(on_row_drop), app);
        gtk_widget_add_controller(box, GTK_EVENT_CONTROLLER(drop));
        g_object_set_data(G_OBJECT(box), "ed-drop", drop);
    }

    g_object_unref(item);
}

static void on_factory_unbind(GtkSignalListItemFactory *factory G_GNUC_UNUSED,
                              GtkListItem *list_item,
                              gpointer data G_GNUC_UNUSED)
{
    GtkWidget *expander = gtk_list_item_get_child(list_item);
    gtk_tree_expander_set_list_row(GTK_TREE_EXPANDER(expander), NULL);

    GtkWidget *box = gtk_tree_expander_get_child(GTK_TREE_EXPANDER(expander));
    if (!box) return;

    /* remove drag source */
    GtkDragSource *drag = g_object_get_data(G_OBJECT(box), "ed-drag");
    if (drag) {
        gtk_widget_remove_controller(box, GTK_EVENT_CONTROLLER(drag));
        g_object_set_data(G_OBJECT(box), "ed-drag", NULL);
    }

    /* remove drop target */
    GtkDropTarget *drop = g_object_get_data(G_OBJECT(box), "ed-drop");
    if (drop) {
        gtk_widget_remove_controller(box, GTK_EVENT_CONTROLLER(drop));
        g_object_set_data(G_OBJECT(box), "ed-drop", NULL);
    }
}

/* ── Refresh & inotify auto-refresh ─────────────────────────────────── */

static void stop_dir_monitor(EdApp *app);
static void start_dir_monitor(EdApp *app);

static void parse_remote_ls_into_store(const char *output, GListStore *store)
{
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

    if (resolved_dir) {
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
    }

    g_strfreev(lines);
}

static void on_root_remote_ls_finish(GObject *source G_GNUC_UNUSED,
                                      GAsyncResult *result, gpointer data)
{
    EdApp *app = data;
    GError *err = NULL;
    char *output = ssh_run_async_finish(result, &err);
    if (!output) {
        g_warning("Remote root ls failed: %s", err ? err->message : "unknown");
        g_clear_error(&err);
        return;
    }
    parse_remote_ls_into_store(output, app->file_store);
    g_free(output);
}

void refresh_file_browser(EdApp *app)
{
    g_list_store_remove_all(app->file_store);

    if (app->ssh_connected) {
        char *title = g_strdup_printf("%s@%s", app->ssh_user, app->ssh_host);
        gtk_label_set_text(GTK_LABEL(app->file_header_label), title);
        g_free(title);
        ssh_run_async(app, "cd ~ && pwd && echo '---' && ls -1pA",
                      on_root_remote_ls_finish, app);
    } else {
        char *cwd = g_get_current_dir();
        char *basename = g_path_get_basename(cwd);
        gtk_label_set_text(GTK_LABEL(app->file_header_label), basename);
        g_free(basename);
        populate_file_store(app, cwd, app->file_store);
        g_free(cwd);
    }

    /* restart monitor for current state (local vs remote) */
    stop_dir_monitor(app);
    start_dir_monitor(app);
}

static gboolean on_debounce_refresh(gpointer data)
{
    EdApp *app = data;
    app->dir_debounce_id = 0;

    g_list_store_remove_all(app->file_store);
    char *cwd = g_get_current_dir();
    populate_file_store(app, cwd, app->file_store);
    g_free(cwd);
    refresh_git_status(app);

    return G_SOURCE_REMOVE;
}

static gboolean on_inotify_event(int fd, GIOCondition cond G_GNUC_UNUSED,
                                  gpointer data)
{
    EdApp *app = data;

    /* drain the inotify fd */
    char buf[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
    ssize_t len;
    while ((len = read(fd, buf, sizeof(buf))) > 0) {
        /* just drain — we only care that something changed */
    }

    g_debug("inotify: change detected");

    /* debounce: reset timer on each batch */
    if (app->dir_debounce_id)
        g_source_remove(app->dir_debounce_id);
    app->dir_debounce_id = g_timeout_add(app->debounce_ms, on_debounce_refresh, app);

    return G_SOURCE_CONTINUE;
}

static void stop_dir_monitor(EdApp *app)
{
    if (app->dir_debounce_id) {
        g_source_remove(app->dir_debounce_id);
        app->dir_debounce_id = 0;
    }
    if (app->inotify_source_id) {
        g_source_remove(app->inotify_source_id);
        app->inotify_source_id = 0;
    }
    if (app->inotify_wd >= 0 && app->inotify_fd >= 0) {
        inotify_rm_watch(app->inotify_fd, app->inotify_wd);
        app->inotify_wd = -1;
    }
    if (app->inotify_fd >= 0) {
        close(app->inotify_fd);
        app->inotify_fd = -1;
    }
}

static void start_dir_monitor(EdApp *app)
{
    if (app->ssh_connected)
        return;

    app->inotify_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (app->inotify_fd < 0) {
        g_warning("inotify_init1 failed: %s", g_strerror(errno));
        return;
    }

    char *cwd = g_get_current_dir();
    app->inotify_wd = inotify_add_watch(app->inotify_fd, cwd,
        IN_CREATE | IN_DELETE | IN_MOVE | IN_MOVED_FROM | IN_MOVED_TO);
    if (app->inotify_wd < 0) {
        g_warning("inotify_add_watch failed for %s: %s", cwd, g_strerror(errno));
        close(app->inotify_fd);
        app->inotify_fd = -1;
        g_free(cwd);
        return;
    }

    app->inotify_source_id = g_unix_fd_add(app->inotify_fd, G_IO_IN,
                                            on_inotify_event, app);

    g_debug("inotify: watching %s (fd=%d wd=%d)",
              cwd, app->inotify_fd, app->inotify_wd);
    g_free(cwd);
}

static void on_refresh_clicked(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    refresh_file_browser((EdApp *)data);
}

/* ── Targeted directory refresh (preserves tree expand state) ──────── */

/* Refresh a single directory's contents in-place.
   Searches the visible (expanded) tree for a directory matching dir_path,
   then repopulates its children store. Falls back to full refresh. */
static void refresh_dir_by_path(EdApp *app, const char *dir_path)
{
    /* Check if this is the root directory */
    gboolean is_root = FALSE;
    if (app->ssh_connected) {
        if (g_strcmp0(dir_path, "~") == 0)
            is_root = TRUE;
    } else {
        char *cwd = g_get_current_dir();
        if (g_strcmp0(dir_path, cwd) == 0)
            is_root = TRUE;
        g_free(cwd);
    }

    if (is_root) {
        g_list_store_remove_all(app->file_store);
        if (app->ssh_connected)
            populate_file_store_remote(app, "~", app->file_store);
        else {
            char *cwd = g_get_current_dir();
            populate_file_store(app, cwd, app->file_store);
            g_free(cwd);
        }
        return;
    }

    /* Search the flat tree model for the directory item */
    guint n = g_list_model_get_n_items(G_LIST_MODEL(app->tree_model));
    for (guint i = 0; i < n; i++) {
        GtkTreeListRow *row = g_list_model_get_item(
            G_LIST_MODEL(app->tree_model), i);
        EdFileItem *item = gtk_tree_list_row_get_item(row);
        gboolean match = (item && item->is_dir && item->path &&
                          strcmp(item->path, dir_path) == 0 &&
                          item->children && item->loaded);
        g_object_unref(row);
        if (match) {
            /* item is still alive (held by the GListStore) */
            g_list_store_remove_all(item->children);
            if (app->ssh_connected)
                populate_file_store_remote(app, dir_path, item->children);
            else
                populate_file_store(app, dir_path, item->children);
            g_object_unref(item);
            return;
        }
        g_object_unref(item);
    }

    /* Fallback: full refresh */
    refresh_file_browser(app);
}

/* ── File/Folder CRUD ──────────────────────────────────────────────── */

/* Helper: get parent directory of a path */
static char *get_parent_dir(const char *path)
{
    char *dir = g_path_get_dirname(path);
    if (!dir || g_strcmp0(dir, ".") == 0) {
        g_free(dir);
        return g_get_current_dir();
    }
    return dir;
}

/* ── Name input dialog ─────────────────────────────────────────────── */

typedef struct {
    EdApp *app;
    GtkWidget *dialog;
    GtkWidget *entry;
    gboolean is_folder;      /* for create ops */
    gboolean is_rename;
    char *target_path;       /* existing path for rename/context */
    char *parent_dir;        /* parent dir for create ops */
} NameDialogCtx;

static void name_dialog_free(NameDialogCtx *ctx)
{
    g_free(ctx->target_path);
    g_free(ctx->parent_dir);
    g_free(ctx);
}

static void on_name_dialog_cancel(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    NameDialogCtx *ctx = data;
    gtk_window_destroy(GTK_WINDOW(ctx->dialog));
    name_dialog_free(ctx);
}

static void do_local_create(NameDialogCtx *ctx, const char *name)
{
    char *fullpath = g_build_filename(ctx->parent_dir, name, NULL);
    if (ctx->is_folder) {
        if (g_mkdir_with_parents(fullpath, 0755) != 0)
            g_warning("Cannot create directory: %s", fullpath);
    } else {
        if (!g_file_set_contents(fullpath, "", 0, NULL))
            g_warning("Cannot create file: %s", fullpath);
        else
            open_file_in_tab(ctx->app, fullpath);
    }
    g_free(fullpath);
}

static void do_remote_create(NameDialogCtx *ctx, const char *name)
{
    char *q_parent = g_shell_quote(ctx->parent_dir);
    char *q_name = g_shell_quote(name);
    char *cmd;
    if (ctx->is_folder)
        cmd = g_strdup_printf("mkdir -p %s/%s", q_parent, q_name);
    else
        cmd = g_strdup_printf("touch %s/%s", q_parent, q_name);
    g_free(q_parent);
    g_free(q_name);

    char *out = ssh_run(ctx->app, cmd);
    g_free(cmd);
    g_free(out);

    if (!ctx->is_folder) {
        char *fullpath = g_strdup_printf("%s/%s", ctx->parent_dir, name);
        open_remote_file_in_tab(ctx->app, fullpath);
        g_free(fullpath);
    }
}

static void do_local_rename(NameDialogCtx *ctx, const char *new_name)
{
    char *dir = get_parent_dir(ctx->target_path);
    char *new_path = g_build_filename(dir, new_name, NULL);
    if (g_rename(ctx->target_path, new_path) != 0)
        g_warning("Rename failed: %s → %s", ctx->target_path, new_path);
    else {
        /* update any open tabs with the old path */
        for (guint i = 0; i < ctx->app->tabs->len; i++) {
            TabInfo *t = g_ptr_array_index(ctx->app->tabs, i);
            if (t->filepath && strcmp(t->filepath, ctx->target_path) == 0) {
                g_free(t->filepath);
                t->filepath = g_strdup(new_path);
                update_tab_label(t);
            }
        }
    }
    g_free(new_path);
    g_free(dir);
}

static void do_remote_rename(NameDialogCtx *ctx, const char *new_name)
{
    char *dir = get_parent_dir(ctx->target_path);
    char *q_old = g_shell_quote(ctx->target_path);
    char *new_path = g_strdup_printf("%s/%s", dir, new_name);
    char *q_new = g_shell_quote(new_path);
    char *cmd = g_strdup_printf("mv %s %s", q_old, q_new);
    g_free(q_old);
    g_free(q_new);

    char *out = ssh_run(ctx->app, cmd);
    g_free(cmd);
    g_free(out);

    /* update open tabs */
    for (guint i = 0; i < ctx->app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(ctx->app->tabs, i);
        if (t->filepath && strcmp(t->filepath, ctx->target_path) == 0) {
            g_free(t->filepath);
            t->filepath = g_strdup(new_path);
            update_tab_label(t);
        }
    }
    g_free(new_path);
    g_free(dir);
}

static void on_name_dialog_ok(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    NameDialogCtx *ctx = data;
    const char *name = gtk_editable_get_text(GTK_EDITABLE(ctx->entry));
    if (!name || !*name) return;

    if (ctx->is_rename) {
        if (ctx->app->ssh_connected)
            do_remote_rename(ctx, name);
        else
            do_local_rename(ctx, name);
    } else {
        if (ctx->app->ssh_connected)
            do_remote_create(ctx, name);
        else
            do_local_create(ctx, name);
    }

    /* Refresh only the affected directory */
    if (ctx->is_rename) {
        char *dir = get_parent_dir(ctx->target_path);
        refresh_dir_by_path(ctx->app, dir);
        g_free(dir);
    } else {
        refresh_dir_by_path(ctx->app, ctx->parent_dir);
    }
    gtk_window_destroy(GTK_WINDOW(ctx->dialog));
    name_dialog_free(ctx);
}

static gboolean on_name_entry_key(GtkEventControllerKey *ctrl G_GNUC_UNUSED,
                                    guint keyval,
                                    guint keycode G_GNUC_UNUSED,
                                    GdkModifierType state G_GNUC_UNUSED,
                                    gpointer data)
{
    NameDialogCtx *ctx = data;
    if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter) {
        on_name_dialog_ok(NULL, ctx);
        return TRUE;
    }
    if (keyval == GDK_KEY_Escape) {
        on_name_dialog_cancel(NULL, ctx);
        return TRUE;
    }
    return FALSE;
}

static void show_name_dialog(EdApp *app, const char *title,
                              const char *initial_text,
                              const char *parent_dir,
                              const char *target_path,
                              gboolean is_folder, gboolean is_rename)
{
    NameDialogCtx *ctx = g_new0(NameDialogCtx, 1);
    ctx->app = app;
    ctx->is_folder = is_folder;
    ctx->is_rename = is_rename;
    ctx->target_path = g_strdup(target_path);
    ctx->parent_dir = g_strdup(parent_dir);

    ctx->dialog = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(ctx->dialog), title);
    gtk_window_set_transient_for(GTK_WINDOW(ctx->dialog), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(ctx->dialog), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(ctx->dialog), 340, -1);
    gtk_window_set_resizable(GTK_WINDOW(ctx->dialog), FALSE);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(vbox, 16);
    gtk_widget_set_margin_end(vbox, 16);
    gtk_widget_set_margin_top(vbox, 16);
    gtk_widget_set_margin_bottom(vbox, 16);

    ctx->entry = gtk_entry_new();
    if (initial_text)
        gtk_editable_set_text(GTK_EDITABLE(ctx->entry), initial_text);
    gtk_box_append(GTK_BOX(vbox), ctx->entry);

    /* select name without extension for rename */
    if (is_rename && initial_text && !is_folder) {
        const char *dot = strrchr(initial_text, '.');
        if (dot && dot != initial_text) {
            int end_pos = (int)(dot - initial_text);
            gtk_editable_select_region(GTK_EDITABLE(ctx->entry), 0, end_pos);
        }
    }

    GtkEventController *key_ctrl = gtk_event_controller_key_new();
    g_signal_connect(key_ctrl, "key-pressed",
                     G_CALLBACK(on_name_entry_key), ctx);
    gtk_widget_add_controller(ctx->entry, key_ctrl);

    GtkWidget *btn_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(btn_box, GTK_ALIGN_END);

    GtkWidget *cancel_btn = gtk_button_new_with_label("Cancel");
    g_signal_connect(cancel_btn, "clicked", G_CALLBACK(on_name_dialog_cancel), ctx);
    gtk_box_append(GTK_BOX(btn_box), cancel_btn);

    GtkWidget *ok_btn = gtk_button_new_with_label(is_rename ? "Rename" : "Create");
    gtk_widget_add_css_class(ok_btn, "suggested-action");
    g_signal_connect(ok_btn, "clicked", G_CALLBACK(on_name_dialog_ok), ctx);
    gtk_box_append(GTK_BOX(btn_box), ok_btn);

    gtk_box_append(GTK_BOX(vbox), btn_box);
    gtk_window_set_child(GTK_WINDOW(ctx->dialog), vbox);
    gtk_window_present(GTK_WINDOW(ctx->dialog));
    gtk_widget_grab_focus(ctx->entry);
}

/* ── Delete confirmation ───────────────────────────────────────────── */

typedef struct {
    EdApp *app;
    char *path;
    gboolean is_dir;
} DeleteCtx;

static void on_delete_response(GObject *source, GAsyncResult *result,
                                gpointer data)
{
    DeleteCtx *ctx = data;
    int choice = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source),
                                                 result, NULL);
    if (choice != 0) goto out; /* not "Delete" */

    if (ctx->app->ssh_connected) {
        char *q_path = g_shell_quote(ctx->path);
        char *cmd = ctx->is_dir
            ? g_strdup_printf("rm -rf %s", q_path)
            : g_strdup_printf("rm -f %s", q_path);
        g_free(q_path);
        char *out = ssh_run(ctx->app, cmd);
        g_free(cmd);
        g_free(out);
    } else {
        if (ctx->is_dir) {
            /* recursive delete via GFile */
            GFile *gf = g_file_new_for_path(ctx->path);
            /* g_file_trash is safer but not always available;
               use rm -rf via spawn for dirs */
            char *argv[] = { "rm", "-rf", ctx->path, NULL };
            g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH,
                         NULL, NULL, NULL, NULL, NULL, NULL);
            g_object_unref(gf);
        } else {
            g_unlink(ctx->path);
        }
    }

    /* close any open tabs for this file */
    for (guint i = 0; i < ctx->app->tabs->len; i++) {
        TabInfo *t = g_ptr_array_index(ctx->app->tabs, i);
        if (t->filepath && strcmp(t->filepath, ctx->path) == 0) {
            t->modified = FALSE; /* skip save prompt */
            close_tab_immediate(ctx->app, t);
            break;
        }
    }

    {
        char *dir = get_parent_dir(ctx->path);
        refresh_dir_by_path(ctx->app, dir);
        g_free(dir);
    }

out:
    g_free(ctx->path);
    g_free(ctx);
}

static void do_delete(EdApp *app, const char *path, gboolean is_dir)
{
    char *basename = g_path_get_basename(path);
    char *msg = g_strdup_printf("Delete \"%s\"?", basename);
    g_free(basename);

    GtkAlertDialog *dlg = gtk_alert_dialog_new("%s", msg);
    g_free(msg);
    gtk_alert_dialog_set_detail(dlg,
        is_dir ? "This will delete the folder and all its contents."
               : "This action cannot be undone.");
    const char *buttons[] = { "Delete", "Cancel", NULL };
    gtk_alert_dialog_set_buttons(dlg, buttons);
    gtk_alert_dialog_set_cancel_button(dlg, 1);
    gtk_alert_dialog_set_default_button(dlg, 1);

    DeleteCtx *ctx = g_new0(DeleteCtx, 1);
    ctx->app = app;
    ctx->path = g_strdup(path);
    ctx->is_dir = is_dir;

    gtk_alert_dialog_choose(dlg, GTK_WINDOW(app->window), NULL,
                             on_delete_response, ctx);
    g_object_unref(dlg);
}

/* ── Context menu ──────────────────────────────────────────────────── */

static void clear_context(EdApp *app)
{
    g_clear_object(&app->context_item);
    g_free(app->context_parent_dir);
    app->context_parent_dir = NULL;
}

static void on_ctx_new_file(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    EdApp *app = data;
    gtk_popover_popdown(GTK_POPOVER(app->file_context_menu));
    show_name_dialog(app, "New File", NULL,
                     app->context_parent_dir, NULL, FALSE, FALSE);
    clear_context(app);
}

static void on_ctx_new_folder(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    EdApp *app = data;
    gtk_popover_popdown(GTK_POPOVER(app->file_context_menu));
    show_name_dialog(app, "New Folder", NULL,
                     app->context_parent_dir, NULL, TRUE, FALSE);
    clear_context(app);
}

static void on_ctx_rename(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    EdApp *app = data;
    gtk_popover_popdown(GTK_POPOVER(app->file_context_menu));
    if (!app->context_item) return;

    show_name_dialog(app, "Rename", app->context_item->name,
                     NULL, app->context_item->path,
                     app->context_item->is_dir, TRUE);
    clear_context(app);
}

static void on_ctx_delete(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    EdApp *app = data;
    gtk_popover_popdown(GTK_POPOVER(app->file_context_menu));
    if (!app->context_item)  return;

    do_delete(app, app->context_item->path, app->context_item->is_dir);
    clear_context(app);
}

static GtkWidget *build_context_menu(EdApp *app)
{
    GtkWidget *popover = gtk_popover_new();
    gtk_popover_set_has_arrow(GTK_POPOVER(popover), FALSE);
    gtk_widget_set_halign(popover, GTK_ALIGN_START);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

    const struct { const char *label; GCallback cb; } items[] = {
        { "New File…",    G_CALLBACK(on_ctx_new_file)   },
        { "New Folder…",  G_CALLBACK(on_ctx_new_folder) },
        { "Rename…",      G_CALLBACK(on_ctx_rename)     },
        { "Delete",       G_CALLBACK(on_ctx_delete)     },
    };

    for (guint i = 0; i < G_N_ELEMENTS(items); i++) {
        GtkWidget *btn = gtk_button_new_with_label(items[i].label);
        gtk_widget_add_css_class(btn, "flat");
        gtk_button_set_has_frame(GTK_BUTTON(btn), FALSE);
        gtk_widget_set_halign(btn, GTK_ALIGN_FILL);
        g_signal_connect(btn, "clicked", items[i].cb, app);
        gtk_box_append(GTK_BOX(box), btn);
    }

    gtk_popover_set_child(GTK_POPOVER(popover), box);
    return popover;
}

static void on_file_tree_right_click(GtkGestureClick *gesture,
                                      int n_press G_GNUC_UNUSED,
                                      double x, double y,
                                      gpointer data)
{
    EdApp *app = data;

    /* find the clicked row */
    GtkSelectionModel *sel_model = gtk_list_view_get_model(
        GTK_LIST_VIEW(app->file_tree));
    guint pos = gtk_single_selection_get_selected(
        GTK_SINGLE_SELECTION(sel_model));

    clear_context(app);

    if (pos != GTK_INVALID_LIST_POSITION) {
        GtkTreeListRow *row = g_list_model_get_item(
            G_LIST_MODEL(sel_model), pos);
        if (row) {
            app->context_item = gtk_tree_list_row_get_item(row);
            if (app->context_item) {
                if (app->context_item->is_dir)
                    app->context_parent_dir = g_strdup(app->context_item->path);
                else
                    app->context_parent_dir = get_parent_dir(app->context_item->path);
            }
            g_object_unref(row);
        }
    }

    if (!app->context_parent_dir) {
        char *cwd = g_get_current_dir();
        app->context_parent_dir = cwd;
    }

    /* position and show the popover */
    GdkRectangle rect = { (int)x, (int)y, 1, 1 };
    gtk_popover_set_pointing_to(GTK_POPOVER(app->file_context_menu), &rect);
    gtk_popover_popup(GTK_POPOVER(app->file_context_menu));

    (void)gesture;
}

/* ── Drag & drop ───────────────────────────────────────────────────── */

static void copy_recursive(const char *src, const char *dest_dir)
{
    char *basename = g_path_get_basename(src);
    char *dest = g_build_filename(dest_dir, basename, NULL);
    g_free(basename);

    if (g_file_test(src, G_FILE_TEST_IS_DIR)) {
        g_mkdir_with_parents(dest, 0755);
        GDir *dir = g_dir_open(src, 0, NULL);
        if (dir) {
            const char *name;
            while ((name = g_dir_read_name(dir)) != NULL) {
                char *child = g_build_filename(src, name, NULL);
                copy_recursive(child, dest);
                g_free(child);
            }
            g_dir_close(dir);
        }
    } else {
        GFile *src_f = g_file_new_for_path(src);
        GFile *dest_f = g_file_new_for_path(dest);
        GError *err = NULL;
        if (!g_file_copy(src_f, dest_f, G_FILE_COPY_NONE, NULL, NULL, NULL, &err)) {
            /* skip if already exists, warn on other errors */
            if (!g_error_matches(err, G_IO_ERROR, G_IO_ERROR_EXISTS))
                g_warning("Copy failed: %s", err->message);
            g_error_free(err);
        }
        g_object_unref(src_f);
        g_object_unref(dest_f);
    }
    g_free(dest);
}

static gboolean on_file_drop(GtkDropTarget *target G_GNUC_UNUSED,
                              const GValue *value,
                              double x G_GNUC_UNUSED,
                              double y G_GNUC_UNUSED,
                              gpointer data)
{
    EdApp *app = data;

    if (!G_VALUE_HOLDS(value, GDK_TYPE_FILE_LIST))
        return FALSE;

    /* determine target directory: selected folder or cwd */
    char *target_dir = NULL;
    GtkSelectionModel *sel_model = gtk_list_view_get_model(
        GTK_LIST_VIEW(app->file_tree));
    guint pos = gtk_single_selection_get_selected(GTK_SINGLE_SELECTION(sel_model));
    if (pos != GTK_INVALID_LIST_POSITION) {
        GtkTreeListRow *row = g_list_model_get_item(G_LIST_MODEL(sel_model), pos);
        if (row) {
            EdFileItem *item = gtk_tree_list_row_get_item(row);
            if (item) {
                if (item->is_dir)
                    target_dir = g_strdup(item->path);
                else
                    target_dir = get_parent_dir(item->path);
                g_object_unref(item);
            }
            g_object_unref(row);
        }
    }
    if (!target_dir)
        target_dir = g_get_current_dir();

    GSList *files = g_value_get_boxed(value);
    for (GSList *l = files; l; l = l->next) {
        GFile *gfile = l->data;
        char *path = g_file_get_path(gfile);
        if (path) {
            if (app->ssh_connected) {
                /* upload via scp-like: cat local | ssh cat > remote */
                if (g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
                    char *basename = g_path_get_basename(path);
                    char *remote_path = g_strdup_printf("%s/%s", target_dir, basename);
                    char *q_remote = g_shell_quote(remote_path);

                    /* check if remote file already exists — skip if so */
                    char *test_cmd = g_strdup_printf("test -e %s && echo EXISTS", q_remote);
                    char *test_out = ssh_run(app, test_cmd);
                    g_free(test_cmd);
                    if (test_out && g_str_has_prefix(test_out, "EXISTS")) {
                        g_warning("Skipping upload: %s already exists", remote_path);
                        g_free(test_out);
                        g_free(q_remote);
                        g_free(remote_path);
                        g_free(basename);
                        g_free(path);
                        continue;
                    }
                    g_free(test_out);
                    g_free(remote_path);
                    char *contents = NULL;
                    gsize len = 0;
                    if (g_file_get_contents(path, &contents, &len, NULL)) {
                        char *remote_cmd = g_strdup_printf("cat > %s", q_remote);
                        char *cmd_str = ssh_build_cmd(app, remote_cmd);
                        g_free(remote_cmd);

                        char **argv = NULL;
                        if (g_shell_parse_argv(cmd_str, NULL, &argv, NULL)) {
                            GSubprocessLauncher *launcher =
                                g_subprocess_launcher_new(
                                    G_SUBPROCESS_FLAGS_STDIN_PIPE);
                            GError *err = NULL;
                            GSubprocess *proc =
                                g_subprocess_launcher_spawnv(launcher,
                                    (const char *const *)argv, &err);
                            g_object_unref(launcher);
                            if (proc) {
                                g_subprocess_communicate_utf8(proc, contents,
                                    NULL, NULL, NULL, NULL);
                                g_object_unref(proc);
                            }
                            g_strfreev(argv);
                        }
                        g_free(cmd_str);
                        g_free(contents);
                    }
                    g_free(q_remote);
                    g_free(basename);
                }
            } else {
                copy_recursive(path, target_dir);
            }
            g_free(path);
        }
    }

    refresh_dir_by_path(app, target_dir);
    g_free(target_dir);
    return TRUE;
}

void build_file_browser(EdApp *app)
{
    app->file_panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(app->file_panel, "file-panel");
    gtk_widget_set_size_request(app->file_panel, 220, -1);

    /* header with refresh button */
    GtkWidget *header = make_panel_header("Explorer", &app->file_header_label);
    GtkWidget *refresh_btn = gtk_button_new_from_icon_name("view-refresh-symbolic");
    gtk_widget_add_css_class(refresh_btn, "flat");
    gtk_widget_add_css_class(refresh_btn, "tab-close-btn");
    gtk_widget_set_margin_end(refresh_btn, 4);
    gtk_widget_set_halign(refresh_btn, GTK_ALIGN_END);
    gtk_widget_set_hexpand(refresh_btn, TRUE);
    g_signal_connect(refresh_btn, "clicked", G_CALLBACK(on_refresh_clicked), app);
    gtk_box_append(GTK_BOX(header), refresh_btn);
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
    g_signal_connect(factory, "setup", G_CALLBACK(on_factory_setup), app);
    g_signal_connect(factory, "bind", G_CALLBACK(on_factory_bind), app);
    g_signal_connect(factory, "unbind", G_CALLBACK(on_factory_unbind), app);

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

    /* Right click → context menu */
    GtkGesture *rclick = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(rclick), GDK_BUTTON_SECONDARY);
    g_signal_connect(rclick, "pressed", G_CALLBACK(on_file_tree_right_click), app);
    gtk_widget_add_controller(app->file_tree, GTK_EVENT_CONTROLLER(rclick));

    /* context menu popover */
    app->file_context_menu = build_context_menu(app);
    gtk_widget_set_parent(app->file_context_menu, app->file_tree);

    /* drag & drop — accept files from external apps */
    GtkDropTarget *drop = gtk_drop_target_new(GDK_TYPE_FILE_LIST, GDK_ACTION_COPY);
    g_signal_connect(drop, "drop", G_CALLBACK(on_file_drop), app);
    gtk_widget_add_controller(app->file_tree, GTK_EVENT_CONTROLLER(drop));

    app->file_scrolled = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(app->file_scrolled),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(app->file_scrolled, TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(app->file_scrolled),
                                  app->file_tree);
    gtk_box_append(GTK_BOX(app->file_panel), app->file_scrolled);

    /* set header to current dir basename */
    char *cwd = g_get_current_dir();
    char *basename = g_path_get_basename(cwd);
    gtk_label_set_text(GTK_LABEL(app->file_header_label), basename);
    g_free(basename);
    populate_file_store(app, cwd, app->file_store);

    g_free(cwd);

    start_dir_monitor(app);
    refresh_git_status(app);
}

/* ── Git status integration ────────────────────────────────────────── */

static void on_git_status_finish(GObject *source G_GNUC_UNUSED,
                                  GAsyncResult *result, gpointer data)
{
    EdApp *app = data;
    GError *err = NULL;
    char *output = g_task_propagate_pointer(G_TASK(result), &err);
    if (!output) {
        g_clear_error(&err);
        return;
    }

    g_hash_table_remove_all(app->git_statuses);

    char **lines = g_strsplit(output, "\n", -1);
    for (int i = 0; lines[i] && lines[i][0]; i++) {
        const char *line = lines[i];
        if (strlen(line) < 4) continue;

        char st = line[1] != ' ' ? line[1] : line[0]; /* prefer working tree status */
        const char *relpath = line + 3;

        /* build absolute path */
        char *abspath = g_build_filename(app->git_root, relpath, NULL);
        /* remove trailing '/' for directories */
        gsize len = strlen(abspath);
        if (len > 0 && abspath[len - 1] == '/')
            abspath[len - 1] = '\0';

        g_hash_table_insert(app->git_statuses, abspath,
                             GINT_TO_POINTER((int)st));
    }
    g_strfreev(lines);
    g_free(output);

    /* re-render file tree to pick up git colours */
    GListModel *model = gtk_tree_list_model_get_model(app->tree_model);
    g_list_model_items_changed(model, 0, g_list_model_get_n_items(model),
                                g_list_model_get_n_items(model));
}

static void git_status_thread(GTask *task, gpointer source G_GNUC_UNUSED,
                               gpointer task_data, GCancellable *cancel G_GNUC_UNUSED)
{
    char *cwd = task_data;
    char *argv[] = { "git", "-C", cwd, "status", "--porcelain", NULL };
    char *out = NULL;
    gboolean ok = g_spawn_sync(NULL, argv, NULL,
                                G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL,
                                NULL, NULL, &out, NULL, NULL, NULL);
    if (ok && out)
        g_task_return_pointer(task, out, g_free);
    else {
        g_free(out);
        g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "git failed");
    }
}

static void on_git_root_finish(GObject *source G_GNUC_UNUSED,
                                GAsyncResult *result, gpointer data)
{
    EdApp *app = data;
    GError *err = NULL;
    char *root = g_task_propagate_pointer(G_TASK(result), &err);
    if (!root) {
        g_clear_error(&err);
        return;
    }

    g_free(app->git_root);
    app->git_root = g_strstrip(root);

    /* now run git status in background */
    GTask *task = g_task_new(NULL, NULL, on_git_status_finish, app);
    g_task_set_task_data(task, g_strdup(app->git_root), g_free);
    g_task_run_in_thread(task, git_status_thread);
    g_object_unref(task);
}

static void git_root_thread(GTask *task, gpointer source G_GNUC_UNUSED,
                              gpointer task_data, GCancellable *cancel G_GNUC_UNUSED)
{
    char *cwd = task_data;
    char *argv[] = { "git", "-C", cwd, "rev-parse", "--show-toplevel", NULL };
    char *out = NULL;
    gboolean ok = g_spawn_sync(NULL, argv, NULL,
                                G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL,
                                NULL, NULL, &out, NULL, NULL, NULL);
    if (ok && out && out[0])
        g_task_return_pointer(task, out, g_free);
    else {
        g_free(out);
        g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "not a repo");
    }
}

void refresh_git_status(EdApp *app)
{
    if (app->ssh_connected) return; /* git status only for local repos */

    char *cwd = g_get_current_dir();
    GTask *task = g_task_new(NULL, NULL, on_git_root_finish, app);
    g_task_set_task_data(task, cwd, g_free);
    g_task_run_in_thread(task, git_root_thread);
    g_object_unref(task);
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
