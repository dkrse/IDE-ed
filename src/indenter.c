#include "ed.h"

/* ── Smart indenter — GtkSourceIndenter implementation ─────────────── */

struct _EdIndenter {
    GObject parent_instance;
};

static void ed_indenter_iface_init(GtkSourceIndenterInterface *iface);

G_DEFINE_TYPE_WITH_CODE(EdIndenter, ed_indenter, G_TYPE_OBJECT,
    G_IMPLEMENT_INTERFACE(GTK_SOURCE_TYPE_INDENTER, ed_indenter_iface_init))

static void ed_indenter_class_init(EdIndenterClass *klass G_GNUC_UNUSED) {}
static void ed_indenter_init(EdIndenter *self G_GNUC_UNUSED) {}

EdIndenter *ed_indenter_new(void)
{
    return g_object_new(ED_TYPE_INDENTER, NULL);
}

/* ── helpers ───────────────────────────────────────────────────────── */

static char *get_line_indent(GtkTextBuffer *buf, int line)
{
    GtkTextIter start, end;
    gtk_text_buffer_get_iter_at_line(buf, &start, line);
    end = start;
    while (!gtk_text_iter_ends_line(&end)) {
        gunichar ch = gtk_text_iter_get_char(&end);
        if (ch != ' ' && ch != '\t')
            break;
        gtk_text_iter_forward_char(&end);
    }
    return gtk_text_iter_get_text(&start, &end);
}

static char *get_line_trimmed(GtkTextBuffer *buf, int line)
{
    GtkTextIter start, end;
    gtk_text_buffer_get_iter_at_line(buf, &start, line);
    end = start;
    if (!gtk_text_iter_ends_line(&end))
        gtk_text_iter_forward_to_line_end(&end);
    char *text = gtk_text_iter_get_text(&start, &end);
    g_strstrip(text);
    return text;
}

static const char *get_lang_id(GtkSourceView *view)
{
    GtkSourceBuffer *buf = GTK_SOURCE_BUFFER(
        gtk_text_view_get_buffer(GTK_TEXT_VIEW(view)));
    GtkSourceLanguage *lang = gtk_source_buffer_get_language(buf);
    return lang ? gtk_source_language_get_id(lang) : NULL;
}

typedef enum {
    LANG_CLASS_UNKNOWN,
    LANG_CLASS_C,
    LANG_CLASS_PYTHON,
} LangClass;

static LangClass classify_lang(const char *lang_id)
{
    if (!lang_id) return LANG_CLASS_UNKNOWN;

    if (g_strcmp0(lang_id, "python")  == 0 ||
        g_strcmp0(lang_id, "python3") == 0)
        return LANG_CLASS_PYTHON;

    static const char *brace_langs[] = {
        "c", "cpp", "chdr", "java", "javascript", "typescript",
        "rust", "go", "css", "json", "vala", "csharp", "php",
        "objc", "scala", "kotlin", "swift", "dart", "glsl",
        NULL
    };
    for (const char **p = brace_langs; *p; p++) {
        if (g_strcmp0(lang_id, *p) == 0)
            return LANG_CLASS_C;
    }
    return LANG_CLASS_UNKNOWN;
}

static gsize indent_width(const char *indent, guint tab_width)
{
    gsize w = 0;
    for (const char *p = indent; *p; p++) {
        if (*p == '\t') w += tab_width;
        else            w++;
    }
    return w;
}

/* Find the matching { for a } by scanning backwards with brace counting */
static int find_matching_open_brace_line(GtkTextBuffer *buf, int brace_line)
{
    GtkTextIter it;
    gtk_text_buffer_get_iter_at_line(buf, &it, brace_line);
    if (!gtk_text_iter_ends_line(&it))
        gtk_text_iter_forward_to_line_end(&it);

    int depth = 0;
    while (gtk_text_iter_backward_char(&it)) {
        gunichar ch = gtk_text_iter_get_char(&it);
        if (ch == '}') depth++;
        else if (ch == '{') {
            if (depth == 0)
                return gtk_text_iter_get_line(&it);
            depth--;
        }
    }
    return 0; /* fallback to line 0 */
}

static gboolean is_python_dedent_keyword(const char *trimmed)
{
    static const char *keywords[] = {
        "return", "break", "pass", "continue", "raise", NULL
    };
    for (const char **kw = keywords; *kw; kw++) {
        size_t klen = strlen(*kw);
        if (strncmp(trimmed, *kw, klen) == 0) {
            char after = trimmed[klen];
            if (after == '\0' || after == ' ' || after == '(')
                return TRUE;
        }
    }
    return FALSE;
}

/* ── is_trigger ────────────────────────────────────────────────────── */

static gboolean
ed_indenter_is_trigger(GtkSourceIndenter *self G_GNUC_UNUSED,
                       GtkSourceView     *view,
                       const GtkTextIter *location G_GNUC_UNUSED,
                       GdkModifierType    state G_GNUC_UNUSED,
                       guint              keyval)
{
    if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter)
        return TRUE;

    if (keyval == GDK_KEY_braceright) {
        const char *lid = get_lang_id(view);
        if (classify_lang(lid) == LANG_CLASS_C)
            return TRUE;
    }

    return FALSE;
}

/* ── indent ────────────────────────────────────────────────────────── */

static void
ed_indenter_indent(GtkSourceIndenter *self G_GNUC_UNUSED,
                   GtkSourceView     *view,
                   GtkTextIter       *iter)
{
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
    int cur_line = gtk_text_iter_get_line(iter);
    guint tab_width = gtk_source_view_get_tab_width(view);
    gboolean use_spaces = gtk_source_view_get_insert_spaces_instead_of_tabs(view);

    /* one indent unit */
    char indent_unit[16];
    if (use_spaces) {
        guint w = tab_width > 15 ? 15 : tab_width;
        memset(indent_unit, ' ', w);
        indent_unit[w] = '\0';
    } else {
        indent_unit[0] = '\t';
        indent_unit[1] = '\0';
    }

    const char *lang_id = get_lang_id(view);
    LangClass lclass = classify_lang(lang_id);

    /* ── handle } typing: find matching { and use its indent ──────── */
    gboolean is_closing_brace = FALSE;
    if (!gtk_text_iter_starts_line(iter)) {
        GtkTextIter before = *iter;
        gtk_text_iter_backward_char(&before);
        if (gtk_text_iter_get_char(&before) == '}')
            is_closing_brace = TRUE;
    }

    if (is_closing_brace && lclass == LANG_CLASS_C) {
        int match_line = find_matching_open_brace_line(buf, cur_line);
        char *match_indent = get_line_indent(buf, match_line);

        /* replace everything before } with the matched indent */
        GtkTextIter line_start;
        gtk_text_buffer_get_iter_at_line(buf, &line_start, cur_line);
        GtkTextIter brace_pos = *iter;
        gtk_text_iter_backward_char(&brace_pos);

        gtk_text_buffer_delete(buf, &line_start, &brace_pos);
        gtk_text_buffer_insert(buf, &line_start, match_indent, -1);
        gtk_text_iter_forward_char(&line_start); /* past } */
        *iter = line_start;

        g_free(match_indent);
        return;
    }

    /* ── Return pressed ───────────────────────────────────────────── */
    int prev_line = cur_line - 1;
    if (prev_line < 0) return;

    char *prev_indent = get_line_indent(buf, prev_line);
    char *prev_trimmed = get_line_trimmed(buf, prev_line);
    gsize prev_width = indent_width(prev_indent, tab_width);

    gboolean do_indent = FALSE;
    gboolean do_dedent = FALSE;

    switch (lclass) {
    case LANG_CLASS_C:
        /* indent after { */
        if (g_str_has_suffix(prev_trimmed, "{"))
            do_indent = TRUE;
        /* no auto-dedent on Return — } typing handles it */
        break;

    case LANG_CLASS_PYTHON:
        /* indent after : */
        if (g_str_has_suffix(prev_trimmed, ":"))
            do_indent = TRUE;
        /* dedent after return/break/pass/continue/raise */
        if (is_python_dedent_keyword(prev_trimmed))
            do_dedent = TRUE;
        break;

    default:
        break;
    }

    /* compute target width */
    gsize target;
    if (do_indent)
        target = prev_width + tab_width;
    else if (do_dedent)
        target = prev_width >= tab_width ? prev_width - tab_width : 0;
    else
        target = prev_width;

    /* build the whitespace string */
    char *new_indent;
    if (use_spaces) {
        new_indent = g_strnfill(target, ' ');
    } else {
        gsize n_tabs = tab_width > 0 ? target / tab_width : 0;
        gsize remainder = tab_width > 0 ? target % tab_width : 0;
        char *tabs = g_strnfill(n_tabs, '\t');
        char *spaces = g_strnfill(remainder, ' ');
        new_indent = g_strconcat(tabs, spaces, NULL);
        g_free(tabs);
        g_free(spaces);
    }

    gtk_text_buffer_insert(buf, iter, new_indent, -1);

    g_free(new_indent);
    g_free(prev_indent);
    g_free(prev_trimmed);
}

/* ── interface init ────────────────────────────────────────────────── */

static void ed_indenter_iface_init(GtkSourceIndenterInterface *iface)
{
    iface->is_trigger = ed_indenter_is_trigger;
    iface->indent     = ed_indenter_indent;
}
