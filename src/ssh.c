#include "ed.h"
#include <sys/stat.h>
#include <stdio.h>

/* ── SSH helpers ───────────────────────────────────────────────────── */

/* Build argv array for ssh command — caller must g_strfreev() the result.
   The ctl_opt and userhost strings are embedded in the array. */
static char **ssh_build_argv(EdApp *app, const char *remote_cmd)
{
    char *ctl_opt = g_strdup_printf("ControlPath=%s", app->ssh_ctl_path);
    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", app->ssh_port);
    char *userhost = g_strdup_printf("%s@%s", app->ssh_user, app->ssh_host);

    /* ssh -o ControlPath=... -p PORT user@host -- remote_cmd */
    char **argv = g_new0(char *, 9);
    argv[0] = g_strdup("ssh");
    argv[1] = g_strdup("-o");
    argv[2] = ctl_opt;         /* takes ownership */
    argv[3] = g_strdup("-p");
    argv[4] = g_strdup(port_str);
    argv[5] = userhost;        /* takes ownership */
    argv[6] = g_strdup("--");
    argv[7] = g_strdup(remote_cmd);
    argv[8] = NULL;
    return argv;
}

/* Legacy string builder — only used by save_current_tab for stdin pipe */
char *ssh_build_cmd(EdApp *app, const char *remote_cmd)
{
    char *q_user_host = g_strdup_printf("%s@%s", app->ssh_user, app->ssh_host);
    char *cmd = g_strdup_printf(
        "ssh -o ControlPath=%s -p %d %s -- %s",
        app->ssh_ctl_path, app->ssh_port, q_user_host, remote_cmd);
    g_free(q_user_host);
    return cmd;
}

char *ssh_run(EdApp *app, const char *remote_cmd)
{
    char **argv = ssh_build_argv(app, remote_cmd);
    char *out = NULL;
    GError *err = NULL;
    int status = 0;

    if (!g_spawn_sync(NULL, argv, NULL,
                      G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL,
                      NULL, NULL, &out, NULL, &status, &err)) {
        g_warning("ssh_run failed: %s", err->message);
        g_error_free(err);
        g_strfreev(argv);
        return NULL;
    }
    g_strfreev(argv);

    if (!g_spawn_check_wait_status(status, NULL)) {
        g_free(out);
        return NULL;
    }
    return out;
}

/* ── Async SSH command ──────────────────────────────────────────────── */

static void on_ssh_async_finish(GObject *source, GAsyncResult *result,
                                gpointer data)
{
    GSubprocess *proc = G_SUBPROCESS(source);
    GTask *task = G_TASK(data);
    GError *err = NULL;
    char *stdout_buf = NULL;

    if (!g_subprocess_communicate_utf8_finish(proc, result,
                                              &stdout_buf, NULL, &err)) {
        g_task_return_error(task, err);
    } else if (!g_subprocess_get_successful(proc)) {
        g_free(stdout_buf);
        g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED,
                                "SSH command exited with error");
    } else {
        g_task_return_pointer(task, stdout_buf, g_free);
    }
    g_object_unref(task);
}

void ssh_run_async(EdApp *app, const char *remote_cmd,
                   GAsyncReadyCallback callback, gpointer user_data)
{
    char **argv = ssh_build_argv(app, remote_cmd);
    GError *err = NULL;

    GSubprocessLauncher *launcher = g_subprocess_launcher_new(
        G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
    GSubprocess *proc = g_subprocess_launcher_spawnv(launcher,
        (const char * const *)argv, &err);
    g_object_unref(launcher);
    g_strfreev(argv);

    GTask *task = g_task_new(NULL, NULL, callback, user_data);

    if (!proc) {
        g_task_return_error(task, err);
        g_object_unref(task);
        return;
    }

    g_subprocess_communicate_utf8_async(proc, NULL, NULL,
                                         on_ssh_async_finish, task);
    g_object_unref(proc);
}

char *ssh_run_async_finish(GAsyncResult *result, GError **error)
{
    return g_task_propagate_pointer(G_TASK(result), error);
}

/* Spawn SSH command returning a GSubprocess with stdout pipe for chunked reading.
   Caller owns the returned GSubprocess (unref when done). Returns NULL on error. */
GSubprocess *ssh_spawn_for_stdout(EdApp *app, const char *remote_cmd)
{
    char **argv = ssh_build_argv(app, remote_cmd);
    GError *err = NULL;

    GSubprocessLauncher *launcher = g_subprocess_launcher_new(
        G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
    GSubprocess *proc = g_subprocess_launcher_spawnv(launcher,
        (const char * const *)argv, &err);
    g_object_unref(launcher);
    g_strfreev(argv);

    if (!proc) {
        g_warning("ssh_spawn_for_stdout: %s", err->message);
        g_error_free(err);
        return NULL;
    }
    return proc;
}

void ssh_stop_master(EdApp *app)
{
    if (!app->ssh_ctl_path) return;

    char *ctl_opt = g_strdup_printf("ControlPath=%s", app->ssh_ctl_path);
    char *userhost = g_strdup_printf("%s@%s", app->ssh_user, app->ssh_host);
    const char *argv[] = {
        "ssh", "-o", ctl_opt, "-O", "exit", userhost, NULL
    };
    g_spawn_sync(NULL, (char **)argv, NULL,
                 G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                 NULL, NULL, NULL, NULL, NULL, NULL);
    g_free(ctl_opt);
    g_free(userhost);

    /* remove socket directory */
    {
        char *dir = g_path_get_dirname(app->ssh_ctl_path);
        rmdir(dir);
        g_free(dir);
    }
    g_free(app->ssh_ctl_path);
    app->ssh_ctl_path = NULL;

    /* clean up askpass script */
    if (app->ssh_askpass_path) {
        unlink(app->ssh_askpass_path);
        g_free(app->ssh_askpass_path);
        app->ssh_askpass_path = NULL;
    }
}

/* ── SSH askpass helper ─────────────────────────────────────────────── */

/* Create a temporary script that echoes the password (for SSH_ASKPASS) */
static char *create_askpass_script(const char *password)
{
    char *path = g_build_filename(g_get_tmp_dir(), "ed-askpass-XXXXXX", NULL);
    int fd = g_mkstemp(path);
    if (fd < 0) { g_free(path); return NULL; }

    /* set executable before writing content */
    fchmod(fd, 0700);

    FILE *f = fdopen(fd, "w");
    if (!f) { close(fd); unlink(path); g_free(path); return NULL; }

    /* Single-quote escape: replace ' with '\'' */
    fprintf(f, "#!/bin/sh\necho '");
    for (const char *p = password; *p; p++) {
        if (*p == '\'')
            fprintf(f, "'\\''");
        else
            fputc(*p, f);
    }
    fprintf(f, "'\n");
    fclose(f);
    return path;
}

static void cleanup_askpass(EdApp *app)
{
    if (app->ssh_askpass_path) {
        unlink(app->ssh_askpass_path);
        g_free(app->ssh_askpass_path);
        app->ssh_askpass_path = NULL;
    }
}

/* ── Establish ControlMaster in background ─────────────────────────── */

static void ssh_establish_master(EdApp *app, const char *password)
{
    cleanup_askpass(app);
    app->ssh_askpass_path = create_askpass_script(password);
    if (!app->ssh_askpass_path) return;

    /* SSH_ASKPASS_REQUIRE=force makes ssh use SSH_ASKPASS even without
       a terminal. setsid detaches from the controlling terminal. */
    char *ctl_opt = g_strdup_printf("ControlPath=%s", app->ssh_ctl_path);
    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", app->ssh_port);
    char *userhost = g_strdup_printf("%s@%s", app->ssh_user, app->ssh_host);

    const char *argv[] = {
        "setsid", "ssh", "-M", "-N",
        "-o", "StrictHostKeyChecking=accept-new",
        "-o", ctl_opt,
        "-o", "ServerAliveInterval=30",
        "-o", "ControlPersist=yes",
        "-p", port_str,
        userhost, NULL
    };
    char **envp = g_environ_setenv(g_get_environ(), "SSH_ASKPASS",
                                    app->ssh_askpass_path, TRUE);
    envp = g_environ_setenv(envp, "SSH_ASKPASS_REQUIRE", "force", TRUE);

    g_spawn_async(NULL, (char **)argv, envp,
                  G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
    g_strfreev(envp);
    g_free(ctl_opt);
    g_free(userhost);
}

/* Once master is ready, connect terminal and clean up.
   Uses exponential backoff: 100ms → 200ms → 400ms → ... → 2000ms (cap).
   Total timeout ~30 seconds. */
#define SSH_POLL_INITIAL_MS    100
#define SSH_POLL_MAX_INTERVAL  2000
#define SSH_POLL_TIMEOUT_MS   30000

typedef struct {
    EdApp *app;
    guint elapsed_ms;
    guint current_interval;
} SshPollCtx;

static gboolean poll_ssh_master_then_connect(gpointer data);

static void schedule_next_poll(SshPollCtx *ctx)
{
    g_timeout_add(ctx->current_interval, poll_ssh_master_then_connect, ctx);
    /* exponential backoff with cap */
    ctx->current_interval = MIN(ctx->current_interval * 2, SSH_POLL_MAX_INTERVAL);
}

static gboolean poll_ssh_master_then_connect(gpointer data)
{
    SshPollCtx *ctx = data;
    EdApp *app = ctx->app;

    if (!app->ssh_ctl_path || !app->ssh_connected) {
        gtk_label_set_text(GTK_LABEL(app->file_header_label), "Files");
        g_free(ctx);
        return G_SOURCE_REMOVE;
    }

    if (g_file_test(app->ssh_ctl_path, G_FILE_TEST_EXISTS)) {
        cleanup_askpass(app);
        refresh_file_browser(app);
        spawn_ssh_session(app);
        start_ssh_file_polling(app);
        g_free(ctx);
        return G_SOURCE_REMOVE;
    }

    ctx->elapsed_ms += ctx->current_interval;

    /* progress feedback in file browser header */
    {
        int dots = ((ctx->elapsed_ms / 500) % 3) + 1;
        char label[64];
        snprintf(label, sizeof(label), "Connecting%.*s", dots, "...");
        gtk_label_set_text(GTK_LABEL(app->file_header_label), label);
    }

    if (ctx->elapsed_ms >= SSH_POLL_TIMEOUT_MS) {
        g_warning("SSH connection timed out after %d seconds",
                  SSH_POLL_TIMEOUT_MS / 1000);
        cleanup_askpass(app);
        app->ssh_connected = FALSE;
        g_free(app->ssh_ctl_path); app->ssh_ctl_path = NULL;
        g_free(app->ssh_host); app->ssh_host = NULL;
        g_free(app->ssh_user); app->ssh_user = NULL;
        gtk_label_set_text(GTK_LABEL(app->file_header_label),
                           "Connection failed");
        g_free(ctx);
        return G_SOURCE_REMOVE;
    }

    /* schedule next poll (don't use G_SOURCE_CONTINUE — interval changes) */
    schedule_next_poll(ctx);
    return G_SOURCE_REMOVE;
}

/* ── Saved SSH connections persistence ─────────────────────────────── */

static char *connections_path(void)
{
    char *dir = g_build_filename(g_get_user_config_dir(), "ed", NULL);
    g_mkdir_with_parents(dir, 0755);
    char *path = g_build_filename(dir, "connections.ini", NULL);
    g_free(dir);
    return path;
}

typedef struct {
    char *name;   /* display label: user@host:port */
    char *host;
    int   port;
    char *user;
} SshBookmark;

static void ssh_bookmark_free(SshBookmark *b)
{
    g_free(b->name);
    g_free(b->host);
    g_free(b->user);
    g_free(b);
}

/* Load saved connections. Returns GPtrArray of SshBookmark*. Caller owns. */
static GPtrArray *load_ssh_bookmarks(void)
{
    GPtrArray *arr = g_ptr_array_new_with_free_func(
        (GDestroyNotify)ssh_bookmark_free);
    char *path = connections_path();
    GKeyFile *kf = g_key_file_new();
    if (!g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL)) {
        g_free(path);
        g_key_file_free(kf);
        return arr;
    }
    g_free(path);

    int count = g_key_file_get_integer(kf, "connections", "count", NULL);
    for (int i = 0; i < count; i++) {
        char key[64];
        g_snprintf(key, sizeof(key), "host%d", i);
        char *host = g_key_file_get_string(kf, "connections", key, NULL);
        if (!host) continue;

        SshBookmark *b = g_new0(SshBookmark, 1);
        b->host = host;

        g_snprintf(key, sizeof(key), "port%d", i);
        b->port = g_key_file_get_integer(kf, "connections", key, NULL);
        if (b->port <= 0) b->port = 22;

        g_snprintf(key, sizeof(key), "user%d", i);
        b->user = g_key_file_get_string(kf, "connections", key, NULL);
        if (!b->user) b->user = g_strdup("");

        if (b->port != 22)
            b->name = g_strdup_printf("%s@%s:%d", b->user, b->host, b->port);
        else
            b->name = g_strdup_printf("%s@%s", b->user, b->host);

        g_ptr_array_add(arr, b);
    }
    g_key_file_free(kf);
    return arr;
}

static void save_ssh_bookmarks(GPtrArray *bookmarks)
{
    GKeyFile *kf = g_key_file_new();
    g_key_file_set_integer(kf, "connections", "count", (int)bookmarks->len);
    for (guint i = 0; i < bookmarks->len; i++) {
        SshBookmark *b = g_ptr_array_index(bookmarks, i);
        char key[64];
        g_snprintf(key, sizeof(key), "host%d", i);
        g_key_file_set_string(kf, "connections", key, b->host);
        g_snprintf(key, sizeof(key), "port%d", i);
        g_key_file_set_integer(kf, "connections", key, b->port);
        g_snprintf(key, sizeof(key), "user%d", i);
        g_key_file_set_string(kf, "connections", key, b->user);
    }
    char *path = connections_path();
    g_key_file_save_to_file(kf, path, NULL);
    g_free(path);
    g_key_file_free(kf);
}

/* Save connection if not already in bookmarks */
static void save_connection_if_new(const char *host, int port, const char *user)
{
    GPtrArray *bookmarks = load_ssh_bookmarks();
    for (guint i = 0; i < bookmarks->len; i++) {
        SshBookmark *b = g_ptr_array_index(bookmarks, i);
        if (g_strcmp0(b->host, host) == 0 && b->port == port &&
            g_strcmp0(b->user, user) == 0) {
            g_ptr_array_free(bookmarks, TRUE);
            return; /* already saved */
        }
    }
    SshBookmark *b = g_new0(SshBookmark, 1);
    b->host = g_strdup(host);
    b->port = port;
    b->user = g_strdup(user);
    b->name = (port != 22)
        ? g_strdup_printf("%s@%s:%d", user, host, port)
        : g_strdup_printf("%s@%s", user, host);
    g_ptr_array_add(bookmarks, b);
    save_ssh_bookmarks(bookmarks);
    g_ptr_array_free(bookmarks, TRUE);
}

/* ── SSH Dialog (plain GtkWindow) ──────────────────────────────────── */

typedef struct {
    GtkWidget *dialog;
    GtkWidget *conn_dropdown;
    GtkWidget *entry_host;
    GtkWidget *entry_port;
    GtkWidget *entry_user;
    GtkWidget *entry_password;
    GtkWidget *btn_delete;
    EdApp *app;
    GPtrArray *bookmarks;
} SshDialog;

static void on_conn_dropdown_changed(GObject *dropdown G_GNUC_UNUSED,
                                      GParamSpec *pspec G_GNUC_UNUSED,
                                      gpointer data)
{
    SshDialog *sd = data;
    guint sel = gtk_drop_down_get_selected(GTK_DROP_DOWN(sd->conn_dropdown));

    /* index 0 = "New connection" */
    if (sel == 0 || sel == GTK_INVALID_LIST_POSITION) {
        gtk_editable_set_text(GTK_EDITABLE(sd->entry_host), "");
        gtk_editable_set_text(GTK_EDITABLE(sd->entry_port), "22");
        const char *u = g_get_user_name();
        gtk_editable_set_text(GTK_EDITABLE(sd->entry_user), u ? u : "");
        gtk_editable_set_text(GTK_EDITABLE(sd->entry_password), "");
        gtk_widget_set_visible(sd->btn_delete, FALSE);
        return;
    }

    guint idx = sel - 1;
    if (idx >= sd->bookmarks->len) return;

    SshBookmark *b = g_ptr_array_index(sd->bookmarks, idx);
    gtk_editable_set_text(GTK_EDITABLE(sd->entry_host), b->host);
    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", b->port);
    gtk_editable_set_text(GTK_EDITABLE(sd->entry_port), port_str);
    gtk_editable_set_text(GTK_EDITABLE(sd->entry_user), b->user);
    gtk_editable_set_text(GTK_EDITABLE(sd->entry_password), "");
    gtk_widget_set_visible(sd->btn_delete, TRUE);

    /* focus password field since host/user are pre-filled */
    gtk_widget_grab_focus(sd->entry_password);
}

static void on_ssh_connect_clicked(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    SshDialog *sd = data;
    const char *host = gtk_editable_get_text(GTK_EDITABLE(sd->entry_host));
    const char *port = gtk_editable_get_text(GTK_EDITABLE(sd->entry_port));
    const char *user = gtk_editable_get_text(GTK_EDITABLE(sd->entry_user));
    const char *pass = gtk_editable_get_text(GTK_EDITABLE(sd->entry_password));

    if (host[0] && user[0]) {
        g_free(sd->app->ssh_host);
        g_free(sd->app->ssh_user);
        g_free(sd->app->ssh_ctl_path);
        sd->app->ssh_host = g_strdup(host);
        sd->app->ssh_user = g_strdup(user);
        {
            gint64 p = g_ascii_strtoll(port, NULL, 10);
            sd->app->ssh_port = (p >= 1 && p <= 65535) ? (int)p : 22;
        }
        {
            char *tmpdir = g_build_filename(g_get_tmp_dir(), "ed-ssh-XXXXXX", NULL);
            if (!g_mkdtemp(tmpdir)) {
                g_free(tmpdir);
                gtk_window_destroy(GTK_WINDOW(sd->dialog));
                g_ptr_array_free(sd->bookmarks, TRUE);
                g_free(sd);
                return;
            }
            sd->app->ssh_ctl_path = g_build_filename(tmpdir, "ctl", NULL);
            g_free(tmpdir);
        }
        sd->app->ssh_connected = TRUE;

        /* save this connection (without password) for future use */
        save_connection_if_new(host, sd->app->ssh_port, user);

        /* establish ControlMaster in background with password */
        ssh_establish_master(sd->app, pass);

        /* poll for socket, then connect terminal + file browser */
        SshPollCtx *poll_ctx = g_new0(SshPollCtx, 1);
        poll_ctx->app = sd->app;
        poll_ctx->current_interval = SSH_POLL_INITIAL_MS;
        schedule_next_poll(poll_ctx);
    }
    gtk_window_destroy(GTK_WINDOW(sd->dialog));
    g_ptr_array_free(sd->bookmarks, TRUE);
    g_free(sd);
}

static void on_ssh_cancel_clicked(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    SshDialog *sd = data;
    gtk_window_destroy(GTK_WINDOW(sd->dialog));
    g_ptr_array_free(sd->bookmarks, TRUE);
    g_free(sd);
}

static void on_ssh_delete_clicked(GtkButton *btn G_GNUC_UNUSED, gpointer data)
{
    SshDialog *sd = data;
    guint sel = gtk_drop_down_get_selected(GTK_DROP_DOWN(sd->conn_dropdown));
    if (sel == 0 || sel == GTK_INVALID_LIST_POSITION) return;

    guint idx = sel - 1;
    if (idx >= sd->bookmarks->len) return;

    g_ptr_array_remove_index(sd->bookmarks, idx);
    save_ssh_bookmarks(sd->bookmarks);

    /* reopen dialog with updated list */
    EdApp *app = sd->app;
    gtk_window_destroy(GTK_WINDOW(sd->dialog));
    g_ptr_array_free(sd->bookmarks, TRUE);
    g_free(sd);
    show_ssh_dialog(app);
}

void show_ssh_dialog(EdApp *app)
{
    GPtrArray *bookmarks = load_ssh_bookmarks();

    GtkWidget *dialog = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(dialog), "SSH Connect");
    gtk_window_set_transient_for(GTK_WINDOW(dialog), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(dialog), 380, -1);
    gtk_window_set_resizable(GTK_WINDOW(dialog), FALSE);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_start(vbox, 16);
    gtk_widget_set_margin_end(vbox, 16);
    gtk_widget_set_margin_top(vbox, 16);
    gtk_widget_set_margin_bottom(vbox, 16);

    /* ── Saved connections dropdown ─────────────────────────────────── */
    const char **labels = g_new0(const char *, bookmarks->len + 2);
    labels[0] = "New connection…";
    for (guint i = 0; i < bookmarks->len; i++) {
        SshBookmark *b = g_ptr_array_index(bookmarks, i);
        labels[i + 1] = b->name;
    }
    labels[bookmarks->len + 1] = NULL;

    GtkWidget *conn_dropdown = gtk_drop_down_new_from_strings(labels);
    g_free(labels);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(conn_dropdown), 0);
    gtk_widget_set_hexpand(conn_dropdown, TRUE);

    GtkWidget *conn_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *conn_lbl = gtk_label_new("Connection");
    gtk_widget_add_css_class(conn_lbl, "dim-label");
    gtk_box_append(GTK_BOX(conn_box), conn_lbl);
    gtk_box_append(GTK_BOX(conn_box), conn_dropdown);

    GtkWidget *btn_delete = gtk_button_new_from_icon_name("edit-delete-symbolic");
    gtk_widget_add_css_class(btn_delete, "flat");
    gtk_widget_set_tooltip_text(btn_delete, "Delete saved connection");
    gtk_widget_set_visible(btn_delete, FALSE);
    gtk_box_append(GTK_BOX(conn_box), btn_delete);

    gtk_box_append(GTK_BOX(vbox), conn_box);

    /* ── Connection fields ──────────────────────────────────────────── */
    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 12);

    GtkWidget *lbl_host = gtk_label_new("Host");
    GtkWidget *lbl_port = gtk_label_new("Port");
    GtkWidget *lbl_user = gtk_label_new("User");
    GtkWidget *lbl_pass = gtk_label_new("Password");
    gtk_widget_set_halign(lbl_host, GTK_ALIGN_END);
    gtk_widget_set_halign(lbl_port, GTK_ALIGN_END);
    gtk_widget_set_halign(lbl_user, GTK_ALIGN_END);
    gtk_widget_set_halign(lbl_pass, GTK_ALIGN_END);
    gtk_widget_add_css_class(lbl_host, "dim-label");
    gtk_widget_add_css_class(lbl_port, "dim-label");
    gtk_widget_add_css_class(lbl_user, "dim-label");
    gtk_widget_add_css_class(lbl_pass, "dim-label");

    GtkWidget *entry_host = gtk_entry_new();
    GtkWidget *entry_port = gtk_entry_new();
    GtkWidget *entry_user = gtk_entry_new();
    GtkWidget *entry_password = gtk_password_entry_new();
    gtk_password_entry_set_show_peek_icon(
        GTK_PASSWORD_ENTRY(entry_password), TRUE);

    gtk_entry_set_placeholder_text(GTK_ENTRY(entry_host), "hostname or IP");
    gtk_editable_set_text(GTK_EDITABLE(entry_port), "22");
    const char *user = g_get_user_name();
    if (user) gtk_editable_set_text(GTK_EDITABLE(entry_user), user);

    gtk_widget_set_hexpand(entry_host, TRUE);
    gtk_widget_set_hexpand(entry_user, TRUE);
    gtk_widget_set_hexpand(entry_password, TRUE);

    gtk_grid_attach(GTK_GRID(grid), lbl_host,       0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), entry_host,      1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), lbl_port,       0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), entry_port,      1, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), lbl_user,       0, 2, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), entry_user,      1, 2, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), lbl_pass,       0, 3, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), entry_password,  1, 3, 1, 1);

    gtk_box_append(GTK_BOX(vbox), grid);

    /* ── Buttons ────────────────────────────────────────────────────── */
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
    sd->conn_dropdown = conn_dropdown;
    sd->entry_host = entry_host;
    sd->entry_port = entry_port;
    sd->entry_user = entry_user;
    sd->entry_password = entry_password;
    sd->btn_delete = btn_delete;
    sd->app = app;
    sd->bookmarks = bookmarks;

    g_signal_connect(conn_dropdown, "notify::selected",
                     G_CALLBACK(on_conn_dropdown_changed), sd);
    g_signal_connect(btn_connect, "clicked",
                     G_CALLBACK(on_ssh_connect_clicked), sd);
    g_signal_connect(btn_cancel, "clicked",
                     G_CALLBACK(on_ssh_cancel_clicked), sd);
    g_signal_connect(btn_delete, "clicked",
                     G_CALLBACK(on_ssh_delete_clicked), sd);

    /* if there are saved connections, select the first one */
    if (bookmarks->len > 0)
        gtk_drop_down_set_selected(GTK_DROP_DOWN(conn_dropdown), 1);

    gtk_window_present(GTK_WINDOW(dialog));
}

/* Spawn a terminal session reusing the ControlMaster socket (no password needed) */
void spawn_ssh_session(EdApp *app)
{
    VteTerminal *term = get_current_terminal(app);
    if (!term) return;

    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", app->ssh_port);

    char *userhost = g_strdup_printf("%s@%s", app->ssh_user, app->ssh_host);
    char *ctl_path_opt = g_strdup_printf("ControlPath=%s", app->ssh_ctl_path);

    const char *argv[] = {
        "ssh",
        "-o", ctl_path_opt,
        "-o", "ServerAliveInterval=30",
        "-p", port_str,
        userhost, NULL
    };

    vte_terminal_reset(term, TRUE, TRUE);
    vte_terminal_spawn_async(
        term, VTE_PTY_DEFAULT, NULL,
        (char **)argv, NULL, G_SPAWN_SEARCH_PATH,
        NULL, NULL, NULL, -1, NULL, NULL, NULL);

    char *title = g_strdup_printf("Terminal — %s", userhost);
    gtk_label_set_text(GTK_LABEL(app->term_header_label), title);
    g_free(title);
    g_free(userhost);
    g_free(ctl_path_opt);
}
