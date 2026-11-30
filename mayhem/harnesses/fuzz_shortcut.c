/*
 * fuzz_shortcut: search-shortcut templates (:shortcut-add key=uri) and the
 * $0-$9 placeholder substitution / query splitting / quoting / URI escaping
 * of shortcut_get_uri. Input: first line = template URI registered under key
 * "k" (and made the default); every further line is a query given to
 * shortcut_get_uri (as typed in ":open <query>").
 */
#include <stdint.h>
#include <string.h>
#include <glib.h>
#include <src/main.h>
#include <src/shortcut.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    char *buf = g_strndup((const char *)data, size);
    char **lines = g_strsplit(buf, "\n", 16);
    Shortcut *sc = shortcut_new();

    if (lines[0]) {
        shortcut_add(sc, "k", lines[0]);
        shortcut_set_default(sc, "k");
        for (int i = 1; lines[i]; i++) {
            g_free(shortcut_get_uri(sc, lines[i]));
        }
        shortcut_remove(sc, "k");
        g_free(shortcut_get_uri(sc, lines[0]));
    }
    shortcut_free(sc);
    g_strfreev(lines);
    g_free(buf);
    return 0;
}
