/*
 * fuzz_util_strings: the string helpers vimb applies to URIs, ex arguments and
 * download names — util_expand (~user, $ENV, ${ENV}, backslash escapes),
 * util_sanitize_uri, util_sanitize_filename, util_strescape, util_str_replace.
 * Input: NUL-free text; for util_str_replace it is split "<search>\n<replace>\n<string>".
 */
#include <stdint.h>
#include <string.h>
#include <glib.h>
#include <src/util.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    char *s = g_strndup((const char *)data, size);
    char *r;

    g_free(util_expand(s, UTIL_EXP_TILDE|UTIL_EXP_DOLLAR));
    g_free(util_expand(s, UTIL_EXP_DOLLAR));
    g_free(util_expand(s, 0));
    g_free(util_sanitize_uri(s));
    g_free(util_strescape(s, NULL));
    g_free(util_strescape(s, "\n\t\""));
    r = g_strdup(s);
    util_sanitize_filename(r);
    g_free(r);

    /* util_str_replace -> g_strsplit, whose contract requires a non-empty
     * delimiter, so only call it with one. */
    char **parts = g_strsplit(s, "\n", 3);
    if (parts[0] && parts[1] && parts[2] && parts[0][0]) {
        g_free(util_str_replace(parts[0], parts[1], parts[2]));
    }
    g_strfreev(parts);
    g_free(s);
    return 0;
}
