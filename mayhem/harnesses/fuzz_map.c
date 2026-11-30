/*
 * fuzz_map: key-mapping notation (<C-x>, <Tab>, <CR>, <Esc>, ... as written in
 * :nmap/:imap/:cmap) and the mapping table (map_insert / map_delete).
 * Input lines: "<mode><op><lhs> <rhs>" where mode is one of n/i/c, op '+'
 * (map), '=' (noremap) or '-' (unmap).
 */
#include <stdint.h>
#include <string.h>
#include <glib.h>
#include <src/main.h>
#include <src/map.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    char *buf = g_strndup((const char *)data, size);
    char **lines = g_strsplit(buf, "\n", 64);
    Client *c = g_new0(Client, 1);

    map_init(c);
    for (int i = 0; lines[i]; i++) {
        char *l = lines[i];
        if (strlen(l) < 3 || !strchr("nic", l[0])) {
            continue;
        }
        char mode = l[0], op = l[1];
        char *lhs = l + 2;
        char *sp  = strchr(lhs, ' ');
        if (op == '-') {
            map_delete(c, lhs, mode);
            continue;
        }
        if (!sp) {
            continue;
        }
        *sp = '\0';
        if (!*lhs || !sp[1]) {
            continue; /* ex_map rejects empty lhs/rhs before map_insert */
        }
        map_insert(c, lhs, sp + 1, mode, op == '+');
    }
    map_cleanup(c);
    g_free(c);
    g_strfreev(lines);
    g_free(buf);
    return 0;
}
