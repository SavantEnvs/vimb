/*
 * fuzz_wildmatch: util_wildmatch(pattern, subject), the glob matcher vimb uses
 * to match page URIs against :autocmd and handler patterns (*, **, ?, {a,b},
 * backslash escapes). Input: "<pattern>\n<subject>".
 */
#include <stdint.h>
#include <string.h>
#include <glib.h>
#include <src/util.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    char *buf = g_strndup((const char *)data, size);
    char *nl  = strchr(buf, '\n');
    const char *pattern = buf, *subject = "";

    if (nl) {
        *nl     = '\0';
        subject = nl + 1;
    }
    util_wildmatch(pattern, subject);
    /* patterns are also matched against other patterns (autocmd!) */
    util_wildmatch(subject, pattern);
    g_free(buf);
    return 0;
}
