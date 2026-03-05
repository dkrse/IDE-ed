#include "ed.h"
#include <dlfcn.h>

/* ── Dynamic loading of libcmark and libwebkitgtk ─────────────────── */

/* cmark function pointers */
static char *(*fn_cmark_markdown_to_html)(const char *, size_t, int);
static gboolean cmark_loaded = FALSE;

/* WebKitGTK function pointers */
static GType (*fn_webkit_web_view_get_type)(void);
static GtkWidget *(*fn_webkit_web_view_new)(void);
static void (*fn_webkit_web_view_load_html)(GtkWidget *, const char *, const char *);
static void *(*fn_webkit_settings_new)(void);
static void (*fn_webkit_settings_set_hw_accel)(void *, int);
static void (*fn_webkit_web_view_set_settings)(GtkWidget *, void *);
static gboolean webkit_loaded = FALSE;

static void load_cmark(void)
{
    static gboolean tried = FALSE;
    if (tried) return;
    tried = TRUE;

    void *lib = dlopen("libcmark.so.0.30.2", RTLD_LAZY);
    if (!lib) lib = dlopen("libcmark.so", RTLD_LAZY);
    if (!lib) return;

    fn_cmark_markdown_to_html = dlsym(lib, "cmark_markdown_to_html");
    if (fn_cmark_markdown_to_html)
        cmark_loaded = TRUE;
}

static void load_webkit(void)
{
    static gboolean tried = FALSE;
    if (tried) return;
    tried = TRUE;

    void *lib = dlopen("libwebkitgtk-6.0.so.4", RTLD_LAZY);
    if (!lib) return;

    fn_webkit_web_view_get_type = dlsym(lib, "webkit_web_view_get_type");
    fn_webkit_web_view_new = dlsym(lib, "webkit_web_view_new");
    fn_webkit_web_view_load_html = dlsym(lib, "webkit_web_view_load_html");
    fn_webkit_settings_new = dlsym(lib, "webkit_settings_new");
    fn_webkit_settings_set_hw_accel = dlsym(lib,
        "webkit_settings_set_hardware_acceleration_policy");
    fn_webkit_web_view_set_settings = dlsym(lib, "webkit_web_view_set_settings");
    if (fn_webkit_web_view_get_type && fn_webkit_web_view_new &&
        fn_webkit_web_view_load_html)
        webkit_loaded = TRUE;
}

gboolean md_preview_available(void)
{
    load_cmark();
    load_webkit();
    return webkit_loaded; /* cmark is optional — we have a fallback */
}

/* ── Basic markdown→HTML fallback (no cmark) ──────────────────────── */

static char *basic_md_to_html(const char *md)
{
    GString *html = g_string_new("");
    char **lines = g_strsplit(md, "\n", -1);
    gboolean in_code = FALSE;
    gboolean in_ul = FALSE;
    gboolean in_ol = FALSE;

    for (int i = 0; lines[i]; i++) {
        const char *line = lines[i];

        /* fenced code blocks */
        if (g_str_has_prefix(line, "```")) {
            if (in_code) {
                g_string_append(html, "</code></pre>\n");
                in_code = FALSE;
            } else {
                const char *lang = line + 3;
                while (*lang == ' ') lang++;
                if (*lang)
                    g_string_append_printf(html,
                        "<pre><code class=\"language-%s\">", lang);
                else
                    g_string_append(html, "<pre><code>");
                in_code = TRUE;
            }
            continue;
        }
        if (in_code) {
            char *escaped = g_markup_escape_text(line, -1);
            g_string_append(html, escaped);
            g_string_append_c(html, '\n');
            g_free(escaped);
            continue;
        }

        /* close lists if line doesn't continue them */
        if (in_ul && !(line[0] == '-' && line[1] == ' ') &&
            !(line[0] == '*' && line[1] == ' ')) {
            g_string_append(html, "</ul>\n");
            in_ul = FALSE;
        }
        if (in_ol && !(line[0] >= '0' && line[0] <= '9')) {
            g_string_append(html, "</ol>\n");
            in_ol = FALSE;
        }

        /* blank line */
        if (line[0] == '\0') {
            if (!in_ul && !in_ol)
                g_string_append(html, "<br>\n");
            continue;
        }

        /* headings */
        if (line[0] == '#') {
            int level = 0;
            while (line[level] == '#' && level < 6) level++;
            if (line[level] == ' ') {
                g_string_append_printf(html, "<h%d>%s</h%d>\n",
                    level, line + level + 1, level);
                continue;
            }
        }

        /* horizontal rule */
        if ((g_str_has_prefix(line, "---") || g_str_has_prefix(line, "***") ||
             g_str_has_prefix(line, "___")) && strlen(line) >= 3) {
            gboolean is_hr = TRUE;
            char c = line[0];
            for (int j = 0; line[j]; j++) {
                if (line[j] != c && line[j] != ' ') { is_hr = FALSE; break; }
            }
            if (is_hr) {
                g_string_append(html, "<hr>\n");
                continue;
            }
        }

        /* unordered list */
        if ((line[0] == '-' || line[0] == '*') && line[1] == ' ') {
            if (!in_ul) {
                g_string_append(html, "<ul>\n");
                in_ul = TRUE;
            }
            g_string_append_printf(html, "<li>%s</li>\n", line + 2);
            continue;
        }

        /* ordered list */
        if (line[0] >= '0' && line[0] <= '9') {
            const char *p = line;
            while (*p >= '0' && *p <= '9') p++;
            if (*p == '.' && *(p+1) == ' ') {
                if (!in_ol) {
                    g_string_append(html, "<ol>\n");
                    in_ol = TRUE;
                }
                g_string_append_printf(html, "<li>%s</li>\n", p + 2);
                continue;
            }
        }

        /* blockquote */
        if (line[0] == '>' && line[1] == ' ') {
            g_string_append_printf(html, "<blockquote>%s</blockquote>\n",
                                    line + 2);
            continue;
        }

        /* regular paragraph */
        g_string_append_printf(html, "<p>%s</p>\n", line);
    }

    if (in_code) g_string_append(html, "</code></pre>\n");
    if (in_ul) g_string_append(html, "</ul>\n");
    if (in_ol) g_string_append(html, "</ol>\n");

    g_strfreev(lines);

    /* inline formatting pass: bold, italic, code, links, images */
    char *result = g_string_free(html, FALSE);

    /* inline code */
    GRegex *re_code = g_regex_new("`([^`]+)`", 0, 0, NULL);
    char *tmp = g_regex_replace(re_code, result, -1, 0,
        "<code>\\1</code>", 0, NULL);
    g_free(result); result = tmp; g_regex_unref(re_code);

    /* bold */
    GRegex *re_bold = g_regex_new("\\*\\*(.+?)\\*\\*", 0, 0, NULL);
    tmp = g_regex_replace(re_bold, result, -1, 0,
        "<strong>\\1</strong>", 0, NULL);
    g_free(result); result = tmp; g_regex_unref(re_bold);

    /* italic */
    GRegex *re_italic = g_regex_new("\\*(.+?)\\*", 0, 0, NULL);
    tmp = g_regex_replace(re_italic, result, -1, 0,
        "<em>\\1</em>", 0, NULL);
    g_free(result); result = tmp; g_regex_unref(re_italic);

    /* images ![alt](url) — must be before links */
    GRegex *re_img = g_regex_new("!\\[([^\\]]*)\\]\\(([^)]+)\\)", 0, 0, NULL);
    tmp = g_regex_replace(re_img, result, -1, 0,
        "<img src=\"\\2\" alt=\"\\1\" style=\"max-width:100%\">", 0, NULL);
    g_free(result); result = tmp; g_regex_unref(re_img);

    /* links [text](url) */
    GRegex *re_link = g_regex_new("\\[([^\\]]*)\\]\\(([^)]+)\\)", 0, 0, NULL);
    tmp = g_regex_replace(re_link, result, -1, 0,
        "<a href=\"\\2\">\\1</a>", 0, NULL);
    g_free(result); result = tmp; g_regex_unref(re_link);

    return result;
}

/* ── Markdown → HTML conversion ───────────────────────────────────── */

static char *md_to_html(const char *markdown)
{
    load_cmark();
    if (cmark_loaded && fn_cmark_markdown_to_html) {
        /* CMARK_OPT_UNSAFE = (1 << 17) to allow raw HTML */
        return fn_cmark_markdown_to_html(markdown, strlen(markdown),
                                          (1 << 17));
    }
    return basic_md_to_html(markdown);
}

/* ── HTML template with KaTeX + Mermaid ───────────────────────────── */

static const char *HTML_TEMPLATE_LIGHT =
    "<!DOCTYPE html><html><head><meta charset='utf-8'>"
    "<link rel='stylesheet' href='https://cdn.jsdelivr.net/npm/katex@0.16.9/dist/katex.min.css'>"
    "<script src='https://cdn.jsdelivr.net/npm/katex@0.16.9/dist/katex.min.js'></script>"
    "<script src='https://cdn.jsdelivr.net/npm/katex@0.16.9/dist/contrib/auto-render.min.js'></script>"
    "<script src='https://cdn.jsdelivr.net/npm/mermaid@10/dist/mermaid.min.js'></script>"
    "<style>"
    "body { font-family: -apple-system, 'Segoe UI', Helvetica, Arial, sans-serif;"
    "  line-height: 1.6; color: #333; max-width: 800px; margin: 0 auto;"
    "  padding: 16px; background: #fff; }"
    "h1,h2,h3,h4,h5,h6 { margin-top: 1.2em; margin-bottom: 0.4em; }"
    "h1 { border-bottom: 1px solid #eee; padding-bottom: 0.3em; }"
    "h2 { border-bottom: 1px solid #eee; padding-bottom: 0.3em; }"
    "pre { background: #f6f8fa; border-radius: 6px; padding: 12px; overflow-x: auto; }"
    "code { background: #f0f0f0; border-radius: 3px; padding: 2px 5px; font-size: 0.9em; }"
    "pre code { background: none; padding: 0; }"
    "blockquote { border-left: 4px solid #dfe2e5; margin: 0; padding: 0.5em 1em; color: #666; }"
    "table { border-collapse: collapse; width: 100%; }"
    "th, td { border: 1px solid #dfe2e5; padding: 6px 13px; }"
    "th { background: #f6f8fa; }"
    "img { max-width: 100%; }"
    "hr { border: none; border-top: 1px solid #eee; }"
    "a { color: #0366d6; text-decoration: none; }"
    "a:hover { text-decoration: underline; }"
    ".mermaid { text-align: center; }"
    "</style>"
    "</head><body>%s"
    "<script>"
    "renderMathInElement(document.body, {"
    "  delimiters: ["
    "    {left: '$$', right: '$$', display: true},"
    "    {left: '$', right: '$', display: false},"
    "    {left: '\\\\(', right: '\\\\)', display: false},"
    "    {left: '\\\\[', right: '\\\\]', display: true}"
    "  ]"
    "});"
    "mermaid.initialize({startOnLoad: true, theme: 'default'});"
    "</script></body></html>";

static const char *HTML_TEMPLATE_DARK =
    "<!DOCTYPE html><html><head><meta charset='utf-8'>"
    "<link rel='stylesheet' href='https://cdn.jsdelivr.net/npm/katex@0.16.9/dist/katex.min.css'>"
    "<script src='https://cdn.jsdelivr.net/npm/katex@0.16.9/dist/katex.min.js'></script>"
    "<script src='https://cdn.jsdelivr.net/npm/katex@0.16.9/dist/contrib/auto-render.min.js'></script>"
    "<script src='https://cdn.jsdelivr.net/npm/mermaid@10/dist/mermaid.min.js'></script>"
    "<style>"
    "body { font-family: -apple-system, 'Segoe UI', Helvetica, Arial, sans-serif;"
    "  line-height: 1.6; color: #abb2bf; max-width: 800px; margin: 0 auto;"
    "  padding: 16px; background: #282c34; }"
    "h1,h2,h3,h4,h5,h6 { margin-top: 1.2em; margin-bottom: 0.4em; color: #e5c07b; }"
    "h1 { border-bottom: 1px solid #3e4451; padding-bottom: 0.3em; }"
    "h2 { border-bottom: 1px solid #3e4451; padding-bottom: 0.3em; }"
    "pre { background: #21252b; border-radius: 6px; padding: 12px; overflow-x: auto; }"
    "code { background: #2c313a; border-radius: 3px; padding: 2px 5px; font-size: 0.9em; color: #e06c75; }"
    "pre code { background: none; padding: 0; color: #abb2bf; }"
    "blockquote { border-left: 4px solid #3e4451; margin: 0; padding: 0.5em 1em; color: #636d83; }"
    "table { border-collapse: collapse; width: 100%; }"
    "th, td { border: 1px solid #3e4451; padding: 6px 13px; }"
    "th { background: #2c313a; }"
    "img { max-width: 100%; }"
    "hr { border: none; border-top: 1px solid #3e4451; }"
    "a { color: #61afef; text-decoration: none; }"
    "a:hover { text-decoration: underline; }"
    ".mermaid { text-align: center; }"
    "</style>"
    "</head><body>%s"
    "<script>"
    "renderMathInElement(document.body, {"
    "  delimiters: ["
    "    {left: '$$', right: '$$', display: true},"
    "    {left: '$', right: '$', display: false},"
    "    {left: '\\\\(', right: '\\\\)', display: false},"
    "    {left: '\\\\[', right: '\\\\]', display: true}"
    "  ]"
    "});"
    "mermaid.initialize({startOnLoad: true, theme: 'dark'});"
    "</script></body></html>";

/* Convert ```mermaid code blocks to <pre class="mermaid"> for mermaid.js */
static char *convert_mermaid_blocks(const char *html)
{
    GRegex *re = g_regex_new(
        "<pre><code class=\"language-mermaid\">(.*?)</code></pre>",
        G_REGEX_DOTALL, 0, NULL);
    if (!re) return g_strdup(html);
    char *result = g_regex_replace(re, html, -1, 0,
        "<pre class=\"mermaid\">\\1</pre>", 0, NULL);
    g_regex_unref(re);
    return result ? result : g_strdup(html);
}

/* ── Preview update ───────────────────────────────────────────────── */

static void md_update_preview(EdApp *app, TabInfo *tab)
{
    if (!tab || !tab->md_webview || !webkit_loaded) return;

    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(GTK_TEXT_BUFFER(tab->buffer), &start, &end);
    char *text = gtk_text_buffer_get_text(GTK_TEXT_BUFFER(tab->buffer),
                                           &start, &end, FALSE);

    char *body_html = md_to_html(text);
    g_free(text);

    char *with_mermaid = convert_mermaid_blocks(body_html);
    g_free(body_html);

    const char *tmpl = app->dark_mode ? HTML_TEMPLATE_DARK : HTML_TEMPLATE_LIGHT;
    char *full_html = g_strdup_printf(tmpl, with_mermaid);
    g_free(with_mermaid);

    /* use file base URI for relative paths */
    char *base_uri = NULL;
    if (tab->filepath) {
        char *dir = g_path_get_dirname(tab->filepath);
        base_uri = g_strdup_printf("file://%s/", dir);
        g_free(dir);
    }
    fn_webkit_web_view_load_html(tab->md_webview, full_html, base_uri);
    g_free(base_uri);
    g_free(full_html);
}

/* debounce timer callback */
static gboolean on_md_debounce(gpointer data)
{
    TabInfo *tab = data;
    tab->md_debounce_id = 0;

    /* find the app — stored on the webview */
    EdApp *app = g_object_get_data(G_OBJECT(tab->md_webview), "ed-app");
    if (app) md_update_preview(app, tab);
    return G_SOURCE_REMOVE;
}

/* called on every buffer change */
static void on_md_buffer_changed(GtkTextBuffer *buf G_GNUC_UNUSED, gpointer data)
{
    TabInfo *tab = data;
    if (!tab->md_webview) return;

    if (tab->md_debounce_id)
        g_source_remove(tab->md_debounce_id);
    tab->md_debounce_id = g_timeout_add(500, on_md_debounce, tab);
}

/* ── Public API ───────────────────────────────────────────────────── */

gboolean is_markdown_file(const char *filepath)
{
    if (!filepath) return FALSE;
    return g_str_has_suffix(filepath, ".md") ||
           g_str_has_suffix(filepath, ".markdown") ||
           g_str_has_suffix(filepath, ".mkd");
}

void md_toggle_preview(EdApp *app, TabInfo *tab)
{
    if (!tab) return;

    if (!md_preview_available()) {
        g_warning("Markdown preview requires libwebkitgtk-6.0 "
                  "(install libwebkitgtk-6.0-4)");
        return;
    }

    if (tab->md_webview) {
        /* close preview */
        if (tab->md_paned) {
            /* ref scrolled so it survives reparenting */
            g_object_ref(tab->scrolled);
            gtk_paned_set_start_child(GTK_PANED(tab->md_paned), NULL);
            gtk_paned_set_end_child(GTK_PANED(tab->md_paned), NULL);
            /* paned gets destroyed when we replace overlay child */
            gtk_overlay_set_child(GTK_OVERLAY(tab->page_widget), tab->scrolled);
            g_object_unref(tab->scrolled);
            tab->md_paned = NULL;
        }
        tab->md_webview = NULL;
        if (tab->md_debounce_id) {
            g_source_remove(tab->md_debounce_id);
            tab->md_debounce_id = 0;
        }
        g_signal_handlers_disconnect_by_func(tab->buffer,
            on_md_buffer_changed, tab);
        return;
    }

    /* open preview — disable GPU rendering to avoid driver issues */
    g_setenv("WEBKIT_DISABLE_DMABUF_RENDERER", "1", TRUE);

    if (fn_webkit_web_view_get_type)
        g_type_ensure(fn_webkit_web_view_get_type());

    /* create webview with HW accel disabled via settings at construction */
    if (fn_webkit_settings_new && fn_webkit_settings_set_hw_accel) {
        void *settings = fn_webkit_settings_new();
        /* WEBKIT_HARDWARE_ACCELERATION_POLICY_NEVER = 2 */
        fn_webkit_settings_set_hw_accel(settings, 2);
        /* Use g_object_new to pass settings at construction */
        tab->md_webview = g_object_new(fn_webkit_web_view_get_type(),
                                        "settings", settings, NULL);
    } else {
        tab->md_webview = fn_webkit_web_view_new();
    }
    if (!tab->md_webview) {
        g_warning("Failed to create WebKitWebView");
        return;
    }
    g_object_set_data(G_OBJECT(tab->md_webview), "ed-app", app);
    gtk_widget_set_hexpand(tab->md_webview, TRUE);
    gtk_widget_set_vexpand(tab->md_webview, TRUE);
    gtk_widget_set_size_request(tab->md_webview, 200, 200);

    tab->md_paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_set_hexpand(tab->md_paned, TRUE);
    gtk_widget_set_vexpand(tab->md_paned, TRUE);

    /* ref scrolled so it survives reparenting */
    g_object_ref(tab->scrolled);
    gtk_overlay_set_child(GTK_OVERLAY(tab->page_widget), NULL);

    gtk_paned_set_start_child(GTK_PANED(tab->md_paned), tab->scrolled);
    g_object_unref(tab->scrolled);
    gtk_paned_set_end_child(GTK_PANED(tab->md_paned), tab->md_webview);
    gtk_paned_set_resize_start_child(GTK_PANED(tab->md_paned), TRUE);
    gtk_paned_set_resize_end_child(GTK_PANED(tab->md_paned), TRUE);
    gtk_paned_set_shrink_start_child(GTK_PANED(tab->md_paned), FALSE);
    gtk_paned_set_shrink_end_child(GTK_PANED(tab->md_paned), FALSE);

    gtk_overlay_set_child(GTK_OVERLAY(tab->page_widget), tab->md_paned);

    /* set paned position to 50% after it gets allocated */
    int w = gtk_widget_get_width(tab->page_widget);
    gtk_paned_set_position(GTK_PANED(tab->md_paned), w > 0 ? w / 2 : 400);

    /* connect for live updates */
    g_signal_connect(tab->buffer, "changed",
                     G_CALLBACK(on_md_buffer_changed), tab);

    /* initial render */
    md_update_preview(app, tab);
}
