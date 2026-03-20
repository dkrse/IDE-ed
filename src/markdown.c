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

/* ── Math protection ──────────────────────────────────────────────── */
/* Protect $$...$$ and $...$ from markdown conversion, then restore
   as <span class="katex-display/katex-inline"> for explicit rendering */

typedef struct {
    GPtrArray *fragments;   /* char* of captured math (with delimiters) */
} MathProtect;

static char *protect_math(const char *text, MathProtect *mp)
{
    mp->fragments = g_ptr_array_new_with_free_func(g_free);
    GString *out = g_string_new(text);

    /* display math $$...$$ (multiline) — must come first */
    GRegex *re_display = g_regex_new("\\$\\$[\\s\\S]+?\\$\\$", 0, 0, NULL);
    if (re_display) {
        GMatchInfo *mi = NULL;
        /* process from end to preserve offsets */
        GPtrArray *matches = g_ptr_array_new();
        g_regex_match(re_display, out->str, 0, &mi);
        while (g_match_info_matches(mi)) {
            int s, e;
            g_match_info_fetch_pos(mi, 0, &s, &e);
            int *pos = g_new(int, 2);
            pos[0] = s; pos[1] = e;
            g_ptr_array_add(matches, pos);
            g_match_info_next(mi, NULL);
        }
        g_match_info_free(mi);
        for (int i = (int)matches->len - 1; i >= 0; i--) {
            int *pos = matches->pdata[i];
            char *frag = g_strndup(out->str + pos[0], pos[1] - pos[0]);
            g_ptr_array_add(mp->fragments, frag);
            char *ph = g_strdup_printf("\x02MATH%u\x02",
                                        mp->fragments->len - 1);
            g_string_erase(out, pos[0], pos[1] - pos[0]);
            g_string_insert(out, pos[0], ph);
            g_free(ph);
            g_free(pos);
        }
        g_ptr_array_free(matches, TRUE);
        g_regex_unref(re_display);
    }

    /* inline math $...$ (no leading/trailing space, no newlines) */
    GRegex *re_inline = g_regex_new("\\$(?!\\s)(?:[^$\\\\\\n]|\\\\.)+?\\$", 0, 0, NULL);
    if (re_inline) {
        GMatchInfo *mi = NULL;
        GPtrArray *matches = g_ptr_array_new();
        g_regex_match(re_inline, out->str, 0, &mi);
        while (g_match_info_matches(mi)) {
            int s, e;
            g_match_info_fetch_pos(mi, 0, &s, &e);
            int *pos = g_new(int, 2);
            pos[0] = s; pos[1] = e;
            g_ptr_array_add(matches, pos);
            g_match_info_next(mi, NULL);
        }
        g_match_info_free(mi);
        for (int i = (int)matches->len - 1; i >= 0; i--) {
            int *pos = matches->pdata[i];
            char *frag = g_strndup(out->str + pos[0], pos[1] - pos[0]);
            g_ptr_array_add(mp->fragments, frag);
            char *ph = g_strdup_printf("\x02MATH%u\x02",
                                        mp->fragments->len - 1);
            g_string_erase(out, pos[0], pos[1] - pos[0]);
            g_string_insert(out, pos[0], ph);
            g_free(ph);
            g_free(pos);
        }
        g_ptr_array_free(matches, TRUE);
        g_regex_unref(re_inline);
    }

    return g_string_free(out, FALSE);
}

static char *restore_math(const char *html, MathProtect *mp)
{
    GString *out = g_string_new(html);

    for (guint i = 0; i < mp->fragments->len; i++) {
        const char *raw = mp->fragments->pdata[i];
        char *ph = g_strdup_printf("\x02MATH%u\x02", i);

        /* remove <p> wrapper if markdown converter wrapped the placeholder */
        char *wrapped = g_strdup_printf("<p>%s</p>", ph);
        if (strstr(out->str, wrapped)) {
            char *pos = strstr(out->str, wrapped);
            gsize off = pos - out->str;
            g_string_erase(out, off, strlen(wrapped));
            g_string_insert(out, off, ph);
        }
        g_free(wrapped);

        /* determine display vs inline and build span */
        char *span;
        if (g_str_has_prefix(raw, "$$") && g_str_has_suffix(raw, "$$")) {
            /* strip $$ delimiters */
            char *inner = g_strndup(raw + 2, strlen(raw) - 4);
            char *escaped = g_markup_escape_text(inner, -1);
            span = g_strdup_printf("<span class=\"katex-display\">%s</span>",
                                    escaped);
            g_free(inner);
            g_free(escaped);
        } else if (raw[0] == '$') {
            char *inner = g_strndup(raw + 1, strlen(raw) - 2);
            char *escaped = g_markup_escape_text(inner, -1);
            span = g_strdup_printf("<span class=\"katex-inline\">%s</span>",
                                    escaped);
            g_free(inner);
            g_free(escaped);
        } else {
            span = g_strdup(raw);
        }

        /* replace placeholder with span */
        char *pos = strstr(out->str, ph);
        if (pos) {
            gsize off = pos - out->str;
            g_string_erase(out, off, strlen(ph));
            g_string_insert(out, off, span);
        }

        g_free(ph);
        g_free(span);
    }

    g_ptr_array_free(mp->fragments, TRUE);
    return g_string_free(out, FALSE);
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

/* ── GFM table conversion (cmark doesn't support tables) ──────────── */

static gboolean is_table_separator(const char *line)
{
    if (!line || line[0] != '|') return FALSE;
    for (const char *p = line; *p; p++) {
        if (*p != '|' && *p != '-' && *p != ':' && *p != ' ')
            return FALSE;
    }
    return strchr(line + 1, '-') != NULL;
}

static void append_table_row(GString *html, const char *line,
                              const char *tag)
{
    g_string_append(html, "<tr>");
    const char *p = line;
    if (*p == '|') p++; /* skip leading | */
    while (*p) {
        const char *cell_start = p;
        while (*p && *p != '|') p++;
        /* trim whitespace */
        const char *cs = cell_start, *ce = p;
        while (cs < ce && *cs == ' ') cs++;
        while (ce > cs && *(ce-1) == ' ') ce--;
        g_string_append_printf(html, "<%s>%.*s</%s>",
                                tag, (int)(ce - cs), cs, tag);
        if (*p == '|') p++;
    }
    g_string_append(html, "</tr>\n");
}

static char *convert_tables(const char *text)
{
    char **lines = g_strsplit(text, "\n", -1);
    GString *out = g_string_new("");
    int i = 0;

    while (lines[i]) {
        /* detect table: line with |, next line is separator */
        if (lines[i][0] == '|' && lines[i+1] &&
            is_table_separator(lines[i+1])) {
            g_string_append(out, "<table>\n<thead>\n");
            append_table_row(out, lines[i], "th");
            g_string_append(out, "</thead>\n<tbody>\n");
            i += 2; /* skip header + separator */
            while (lines[i] && lines[i][0] == '|') {
                append_table_row(out, lines[i], "td");
                i++;
            }
            g_string_append(out, "</tbody>\n</table>\n");
        } else {
            g_string_append(out, lines[i]);
            g_string_append_c(out, '\n');
            i++;
        }
    }
    g_strfreev(lines);
    return g_string_free(out, FALSE);
}

/* ── Markdown → HTML conversion (with math protection) ────────────── */

static char *md_to_html(const char *markdown)
{
    /* Step 1: protect math expressions before markdown conversion */
    MathProtect mp;
    char *protected = protect_math(markdown, &mp);

    /* Step 2: convert tables (GFM extension, not in cmark) */
    char *with_tables = convert_tables(protected);
    g_free(protected);
    protected = with_tables;

    /* Step 3: convert markdown to HTML */
    char *body_html;
    load_cmark();
    if (cmark_loaded && fn_cmark_markdown_to_html) {
        /* CMARK_OPT_UNSAFE = (1 << 17) to allow raw HTML */
        body_html = fn_cmark_markdown_to_html(protected, strlen(protected),
                                               (1 << 17));
    } else {
        body_html = basic_md_to_html(protected);
    }
    g_free(protected);

    /* Step 3: restore math as KaTeX spans */
    char *result = restore_math(body_html, &mp);
    g_free(body_html);

    return result;
}

/* ── HTML template with KaTeX + Mermaid ───────────────────────────── */

static const char *HTML_TEMPLATE_LIGHT =
    "<!DOCTYPE html><html><head><meta charset='utf-8'>"
    "<link rel='stylesheet' href='https://cdn.jsdelivr.net/npm/katex@0.16.9/dist/katex.min.css'>"
    "<script src='https://cdn.jsdelivr.net/npm/katex@0.16.9/dist/katex.min.js'></script>"
    "<script src='https://cdn.jsdelivr.net/npm/mermaid@10/dist/mermaid.min.js'></script>"
    "<style>"
    "body { font-family: -apple-system, 'Segoe UI', Helvetica, Arial, sans-serif;"
    "  line-height: 1.6; color: #333;"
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
    ".katex-display { display: block; text-align: center; margin: 1em 0; }"
    "</style>"
    "</head><body>%s"
    "<script>"
    "if (typeof katex !== 'undefined') {"
    "  document.querySelectorAll('.katex-display').forEach(function(el) {"
    "    try { katex.render(el.textContent, el, { displayMode: true, throwOnError: false }); }"
    "    catch(e) {}"
    "  });"
    "  document.querySelectorAll('.katex-inline').forEach(function(el) {"
    "    try { katex.render(el.textContent, el, { displayMode: false, throwOnError: false }); }"
    "    catch(e) {}"
    "  });"
    "}"
    "mermaid.initialize({startOnLoad: true, theme: 'default'});"
    "</script></body></html>";

static const char *HTML_TEMPLATE_DARK =
    "<!DOCTYPE html><html><head><meta charset='utf-8'>"
    "<link rel='stylesheet' href='https://cdn.jsdelivr.net/npm/katex@0.16.9/dist/katex.min.css'>"
    "<script src='https://cdn.jsdelivr.net/npm/katex@0.16.9/dist/katex.min.js'></script>"
    "<script src='https://cdn.jsdelivr.net/npm/mermaid@10/dist/mermaid.min.js'></script>"
    "<style>"
    "body { font-family: -apple-system, 'Segoe UI', Helvetica, Arial, sans-serif;"
    "  line-height: 1.6; color: #abb2bf;"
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
    ".katex-display { display: block; text-align: center; margin: 1em 0; }"
    "</style>"
    "</head><body>%s"
    "<script>"
    "if (typeof katex !== 'undefined') {"
    "  document.querySelectorAll('.katex-display').forEach(function(el) {"
    "    try { katex.render(el.textContent, el, { displayMode: true, throwOnError: false }); }"
    "    catch(e) {}"
    "  });"
    "  document.querySelectorAll('.katex-inline').forEach(function(el) {"
    "    try { katex.render(el.textContent, el, { displayMode: false, throwOnError: false }); }"
    "    catch(e) {}"
    "  });"
    "}"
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

static void md_update_preview_tab(EdApp *app, MdPreviewTab *preview)
{
    if (!preview || !preview->md_webview || !preview->source_tab || !webkit_loaded)
        return;

    TabInfo *tab = preview->source_tab;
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
    fn_webkit_web_view_load_html(preview->md_webview, full_html, base_uri);
    g_free(base_uri);
    g_free(full_html);
}

/* debounce timer callback */
static gboolean on_md_debounce(gpointer data)
{
    MdPreviewTab *preview = data;
    preview->md_debounce_id = 0;

    EdApp *app = g_object_get_data(G_OBJECT(preview->md_webview), "ed-app");
    if (app) md_update_preview_tab(app, preview);
    return G_SOURCE_REMOVE;
}

/* called on every buffer change */
static void on_md_buffer_changed(GtkTextBuffer *buf G_GNUC_UNUSED, gpointer data)
{
    MdPreviewTab *preview = data;
    if (!preview->md_webview) return;

    if (preview->md_debounce_id)
        g_source_remove(preview->md_debounce_id);
    preview->md_debounce_id = g_timeout_add(500, on_md_debounce, preview);
}

/* close button handler for preview tabs */
static void on_md_tab_close_clicked(GtkButton *btn, gpointer data G_GNUC_UNUSED)
{
    EdApp *app = g_object_get_data(G_OBJECT(btn), "ed-app");
    GtkWidget *page_w = g_object_get_data(G_OBJECT(btn), "ed-page");

    for (guint i = 0; i < app->md_previews->len; i++) {
        MdPreviewTab *preview = app->md_previews->pdata[i];
        if (preview->page_widget == page_w) {
            md_close_preview(app, preview);
            return;
        }
    }
}

/* ── Public API ───────────────────────────────────────────────────── */

gboolean is_markdown_file(const char *filepath)
{
    if (!filepath) return FALSE;
    return g_str_has_suffix(filepath, ".md") ||
           g_str_has_suffix(filepath, ".markdown") ||
           g_str_has_suffix(filepath, ".mkd");
}

MdPreviewTab *md_find_preview_for_tab(EdApp *app, TabInfo *tab)
{
    if (!app->md_previews) return NULL;
    for (guint i = 0; i < app->md_previews->len; i++) {
        MdPreviewTab *p = app->md_previews->pdata[i];
        if (p->source_tab == tab)
            return p;
    }
    return NULL;
}

MdPreviewTab *md_get_current_preview(EdApp *app)
{
    if (!app->md_previews) return NULL;
    int page = gtk_notebook_get_current_page(GTK_NOTEBOOK(app->notebook));
    if (page < 0) return NULL;
    GtkWidget *page_w = gtk_notebook_get_nth_page(GTK_NOTEBOOK(app->notebook), page);
    for (guint i = 0; i < app->md_previews->len; i++) {
        MdPreviewTab *p = app->md_previews->pdata[i];
        if (p->page_widget == page_w)
            return p;
    }
    return NULL;
}

void md_zoom(MdPreviewTab *preview, double delta)
{
    if (!preview || !preview->md_webview) return;
    double zoom = 1.0;
    g_object_get(preview->md_webview, "zoom-level", &zoom, NULL);
    zoom += delta;
    if (zoom < 0.25) zoom = 0.25;
    if (zoom > 5.0) zoom = 5.0;
    g_object_set(preview->md_webview, "zoom-level", zoom, NULL);
}

void md_close_preview(EdApp *app, MdPreviewTab *preview)
{
    if (!preview) return;

    /* disconnect buffer signal */
    if (preview->buffer_handler && preview->source_tab) {
        g_signal_handler_disconnect(preview->source_tab->buffer,
                                     preview->buffer_handler);
        preview->buffer_handler = 0;
    }

    if (preview->md_debounce_id) {
        g_source_remove(preview->md_debounce_id);
        preview->md_debounce_id = 0;
    }

    /* remove notebook page */
    int page = gtk_notebook_page_num(GTK_NOTEBOOK(app->notebook),
                                      preview->page_widget);
    if (page >= 0)
        gtk_notebook_remove_page(GTK_NOTEBOOK(app->notebook), page);

    g_ptr_array_remove(app->md_previews, preview);
    g_free(preview);
}

void md_toggle_preview(EdApp *app, TabInfo *tab)
{
    if (!tab) return;

    if (!md_preview_available()) {
        g_warning("Markdown preview requires libwebkitgtk-6.0 "
                  "(install libwebkitgtk-6.0-4)");
        return;
    }

    /* check if preview already exists for this tab — close it */
    MdPreviewTab *existing = md_find_preview_for_tab(app, tab);
    if (existing) {
        md_close_preview(app, existing);
        return;
    }

    /* open preview in new tab */
    g_setenv("WEBKIT_DISABLE_DMABUF_RENDERER", "1", TRUE);

    if (fn_webkit_web_view_get_type)
        g_type_ensure(fn_webkit_web_view_get_type());

    MdPreviewTab *preview = g_new0(MdPreviewTab, 1);
    preview->source_tab = tab;

    /* create webview with HW accel disabled */
    if (fn_webkit_settings_new && fn_webkit_settings_set_hw_accel) {
        void *settings = fn_webkit_settings_new();
        fn_webkit_settings_set_hw_accel(settings, 2);
        preview->md_webview = g_object_new(fn_webkit_web_view_get_type(),
                                            "settings", settings, NULL);
    } else {
        preview->md_webview = fn_webkit_web_view_new();
    }
    if (!preview->md_webview) {
        g_warning("Failed to create WebKitWebView");
        g_free(preview);
        return;
    }
    g_object_set_data(G_OBJECT(preview->md_webview), "ed-app", app);
    gtk_widget_set_hexpand(preview->md_webview, TRUE);
    gtk_widget_set_vexpand(preview->md_webview, TRUE);

    /* page widget is just a box wrapping the webview */
    preview->page_widget = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(preview->page_widget), preview->md_webview);

    /* tab label: "Preview: filename" + close button */
    char *basename = tab->filepath
        ? g_path_get_basename(tab->filepath) : g_strdup("untitled");
    char *title = g_strdup_printf("Preview: %s", basename);
    g_free(basename);

    preview->label_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    preview->label = gtk_label_new(title);
    g_free(title);
    gtk_widget_add_css_class(preview->label, "tab-label");
    gtk_box_append(GTK_BOX(preview->label_box), preview->label);

    GtkWidget *close_btn = gtk_button_new_from_icon_name("window-close-symbolic");
    gtk_widget_add_css_class(close_btn, "flat");
    gtk_widget_add_css_class(close_btn, "tab-close-btn");
    g_object_set_data(G_OBJECT(close_btn), "ed-app", app);
    g_object_set_data(G_OBJECT(close_btn), "ed-page", preview->page_widget);
    g_signal_connect(close_btn, "clicked",
                     G_CALLBACK(on_md_tab_close_clicked), NULL);
    gtk_box_append(GTK_BOX(preview->label_box), close_btn);

    /* add to notebook */
    if (!app->md_previews)
        app->md_previews = g_ptr_array_new();
    g_ptr_array_add(app->md_previews, preview);

    int idx = gtk_notebook_append_page(GTK_NOTEBOOK(app->notebook),
                                        preview->page_widget,
                                        preview->label_box);
    gtk_notebook_set_tab_reorderable(GTK_NOTEBOOK(app->notebook),
                                      preview->page_widget, TRUE);
    gtk_notebook_set_current_page(GTK_NOTEBOOK(app->notebook), idx);

    /* connect for live updates */
    preview->buffer_handler = g_signal_connect(tab->buffer, "changed",
                                                G_CALLBACK(on_md_buffer_changed),
                                                preview);

    /* initial render */
    md_update_preview_tab(app, preview);
}
