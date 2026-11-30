/*
 * fuzz_ex_autocmd: vimb's ex command language as read from the config file,
 * --cmd and the input box (ex_run_string: count, name abbreviation, bang,
 * lhs/rhs parsing, | separated command lists, escapes) together with the
 * autocmd machinery it drives (:augroup, :autocmd[!] <event> <pattern> <cmd>,
 * autocmd_run on every event). Running autocmds re-enters ex_run_string,
 * which is where upstream fixed a use-after-free (992336f5d5).
 *
 * Input: lines. A line starting with '@' is a page URI to fire the
 * autocmds for; every other line is an ex command.
 *
 * Allow-list: only commands that work on a Client without a live
 * WebView/window may run — autocmd/augroup, the (un)map family, handler-*
 * and shortcut-*. Each ex line must start (after vimb's own leading ':' /
 * whitespace / count skipping, see parse()) with a non-empty prefix of one
 * of those names (allowed[]); other lines are rejected with -1. This
 * first-command allow-list is NOT a library precondition: vimb handles an
 * unknown command itself. It is there to keep the fuzzer productive — almost
 * every random line is an unknown command, which hits upstream's
 * parse_command_name over-read (src/ex.c:715 tests the pointer *input
 * instead of the character **input) on nearly every input and stalls the
 * campaign. That bug stays reachable (and is found) through '|' and autocmd
 * bodies, which are not allow-listed. Commands
 * reached later — after '|' or inside an autocmd body — are not
 * allow-listed (they are what vimb itself parses), so the deny-list below
 * still applies to every word. The others spawn processes (:shellcmd, :shellex), touch
 * files (:source, :save, :bma, :q*), or drive the WebView/GTK window
 * (:open, :eval, :set, :tab*, :quit, :normal, ...). Because autocmd bodies are
 * run later by vimb itself, the check is applied to every word of the
 * input, not only to the first command of a line: vimb resolves a command
 * name by prefix (parse_command_name) from a run of non-space, non-'!' bytes,
 * and the only transformation ex applies to command text is dropping
 * backslashes, so any spelling of a denied command contains a run of
 * [a-z-] that is a prefix of the denied name. Such inputs are rejected.
 */
#include <stdint.h>
#include <string.h>
#include <glib.h>
#include <gtk/gtk.h>
#include <src/main.h>
#include <src/ex.h>
#include <src/autocmd.h>
#include <src/map.h>
#include <src/handler.h>
#include <src/shortcut.h>

static const char *denied[] = {
    "bma", "bmr", "cleardata", "hardcopy", "eval", "normal", "open", "quit",
    "quitall", "qunshift", "qclear", "qpop", "qpush", "register", "save",
    "set", "shellcmd", "shellex", "source", "tabopen", "tabclose", "tabnext",
    "tabprev", "tabprevious", "tabfirst", "tablast",
};

static const char *allowed[] = {
    "autocmd", "augroup", "cmap", "cnoremap", "cunmap", "handler-add",
    "handler-remove", "imap", "inoremap", "iunmap", "nmap", "nnoremap",
    "nunmap", "shortcut-add", "shortcut-default", "shortcut-remove",
};

static GtkTextBuffer *buffer;

/* The first command of an ex line, located the way ex.c's parse() and
 * parse_command_name() do, must be an allow-listed command name. */
static gboolean line_allowed(const char *line)
{
    const char *p = line;
    while (*p == ':' || *p == ' ' || *p == '\t') {
        p++;
    }
    while (*p >= '0' && *p <= '9') {
        p++;
    }
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    const char *start = p;
    while (*p && *p != ' ' && *p != '\t' && *p != '!') {
        p++;
    }
    size_t len = p - start;
    if (!len) {
        return FALSE;
    }
    for (size_t i = 0; i < G_N_ELEMENTS(allowed); i++) {
        if (len <= strlen(allowed[i]) && !strncmp(start, allowed[i], len)) {
            return TRUE;
        }
    }
    return FALSE;
}

static gboolean is_word_char(char ch)
{
    return (ch >= 'a' && ch <= 'z') || ch == '-';
}

static gboolean input_allowed(const char *s)
{
    const char *p = s;
    while (*p) {
        if (!is_word_char(*p)) {
            p++;
            continue;
        }
        const char *start = p;
        while (*p && is_word_char(*p)) {
            p++;
        }
        size_t len = p - start;
        for (size_t i = 0; i < G_N_ELEMENTS(denied); i++) {
            if (len <= strlen(denied[i]) && !strncmp(start, denied[i], len)) {
                return FALSE;
            }
        }
    }
    return TRUE;
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
    /* vb_echo() writes error messages into the input box's text buffer; a
     * GtkTextBuffer needs no display. There is no input widget, so
     * gtk_widget_is_focus(NULL) just returns FALSE. */
    buffer = gtk_text_buffer_new(NULL);
    return 0;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    char *buf = g_strndup((const char *)data, size);
    if (!input_allowed(buf)) {
        g_free(buf);
        return -1;
    }

    char **lines = g_strsplit(buf, "\n", 128);
    for (int i = 0; lines[i]; i++) {
        if (lines[i][0] && lines[i][0] != '@' && !line_allowed(lines[i])) {
            g_strfreev(lines);
            g_free(buf);
            return -1;
        }
    }

    Client *c = g_new0(Client, 1);
    c->buffer           = buffer;
    c->handler          = handler_new();
    c->config.shortcuts = shortcut_new();
    map_init(c);
    autocmd_init(c);

    GPtrArray *uris = g_ptr_array_new();
    for (int i = 0; lines[i]; i++) {
        if (lines[i][0] == '@') {
            g_ptr_array_add(uris, lines[i] + 1);
        } else if (lines[i][0]) {
            ex_run_string(c, lines[i], FALSE);
        }
    }
    if (!uris->len) {
        g_ptr_array_add(uris, "https://example.org/index.html");
    }
    for (guint u = 0; u < uris->len; u++) {
        for (int ev = AU_ALL; ev <= AU_DOWNLOAD_FAILED; ev++) {
            autocmd_run(c, ev, g_ptr_array_index(uris, u), NULL);
        }
    }
    autocmd_run(c, AU_LOAD_FINISHED, NULL, "end");

    if (c->state.input_timer) {
        g_source_remove(c->state.input_timer);
    }
    gtk_text_buffer_set_text(buffer, "", 0);
    g_ptr_array_free(uris, TRUE);
    g_strfreev(lines);
    autocmd_cleanup(c);
    map_cleanup(c);
    handler_free(c->handler);
    shortcut_free(c->config.shortcuts);
    g_free(c);
    g_free(buf);
    return 0;
}
