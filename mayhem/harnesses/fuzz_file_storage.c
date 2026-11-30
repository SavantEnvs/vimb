/*
 * fuzz_file_storage: the line-based state files vimb reads back on start-up
 * and on every completion request (bookmarks, history, command/search history,
 * read-later queue, closed tabs).
 *
 * The input is the file content; it is written to a private scratch file
 * (rewritten before every group of calls, so each run depends only on its
 * input). The first line of the input doubles as the user's query / tag
 * string, the way the input box passes it to the completion functions.
 *
 * Parsers reached:
 *  - bookmark.c: load -> util_strv_to_unique_list -> line_to_bookmark
 *    ("uri\ttitle\ttags"), bookmark_contains_all_tags, the tag collection in
 *    bookmark_fill_tag_completion, bookmark_remove's line rewrite, and the
 *    queue (bookmark_queue_pop);
 *  - history.c: load -> line_to_history, history_item_contains_all_tags,
 *    history_fill_completion (all three types), history_get_list and
 *    history_cleanup's de-duplicating rewrite;
 *  - the generic I/O: util_get_lines, FileStorage (read-only and read-write),
 *    util_file_pop_line and util_file_prepend_line.
 *
 * State: vb.files[] and vb.storage[] are pointed at the scratch file and the
 * FileStorage objects are created and freed per input; vb.config.history_max
 * is set once to vimb's default (2000, setting.c "history-max-items").
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <glib.h>
#include <gio/gio.h>
#include <src/main.h>
#include <src/util.h>
#include <src/file-storage.h>
#include <src/bookmark.h>
#include <src/history.h>
#include <src/completion.h>

extern struct Vimb vb;

static char *dir;
static char *path;

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
    const char *tmp = getenv("TMPDIR");
    dir  = g_build_filename(tmp && *tmp ? tmp : "/tmp", "vimb-fuzz-XXXXXX", NULL);
    if (!g_mkdtemp(dir)) {
        abort();
    }
    path = g_build_filename(dir, "state", NULL);
    vb.config.history_max = 2000;
    return 0;
}

static void write_input(const uint8_t *data, size_t size)
{
    /* g_file_set_contents fsyncs when it replaces an existing file; start
     * from no file so every rewrite is a cheap create. */
    unlink(path);
    if (!g_file_set_contents(path, (const char *)data, size, NULL)) {
        abort();
    }
}

static void storage_open(int readonly)
{
    vb.storage[STORAGE_HISTORY] = file_storage_new(dir, "state", readonly);
    vb.storage[STORAGE_COMMAND] = file_storage_new(dir, "state", readonly);
    vb.storage[STORAGE_SEARCH]  = file_storage_new(dir, "state", readonly);
}

static void storage_close(void)
{
    file_storage_free(vb.storage[STORAGE_HISTORY]);
    file_storage_free(vb.storage[STORAGE_COMMAND]);
    file_storage_free(vb.storage[STORAGE_SEARCH]);
    vb.storage[STORAGE_HISTORY] = vb.storage[STORAGE_COMMAND] = vb.storage[STORAGE_SEARCH] = NULL;
}

static void complete(gboolean (*fill)(GListStore *, const char *), const char *query)
{
    GListStore *store = g_list_store_new(COMPLETION_TYPE_ITEM);
    fill(store, query);
    fill(store, "");
    g_object_unref(store);
}

static void complete_history(HistoryType type, const char *query)
{
    GListStore *store = g_list_store_new(COMPLETION_TYPE_ITEM);
    history_fill_completion(store, type, query);
    history_fill_completion(store, type, "");
    g_object_unref(store);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    char *line;
    int count = 0;
    char *text  = g_strndup((const char *)data, size);
    char *query = g_strndup(text, strcspn(text, "\n"));

    vb.files[FILES_BOOKMARK] = path;
    vb.files[FILES_QUEUE]    = path;

    /* bookmarks */
    write_input(data, size);
    complete(bookmark_fill_completion, query);
    complete(bookmark_fill_tag_completion, query);
    bookmark_remove(query);
    write_input(data, size);
    line = bookmark_queue_pop(&count);
    g_free(line);

    /* history (read-only storage: in-memory appends, no rewrite) */
    write_input(data, size);
    storage_open(TRUE);
    complete_history(HISTORY_URL, query);
    complete_history(HISTORY_COMMAND, query);
    complete_history(HISTORY_SEARCH, query);
    g_list_free_full(history_get_list(INPUT_COMMAND, query), g_free);
    g_list_free_full(history_get_list(INPUT_SEARCH_FORWARD, query), g_free);
    storage_close();

    /* history (read-write storage): cleanup rewrites the file de-duplicated */
    write_input(data, size);
    storage_open(FALSE);
    history_cleanup();
    storage_close();
    g_strfreev(util_get_lines(path));

    /* generic line I/O */
    write_input(data, size);
    g_strfreev(util_get_lines(path));

    FileStorage *ro = file_storage_new(dir, "state", TRUE);
    file_storage_append(ro, "%s\n", "http://example.org/ appended");
    g_strfreev(file_storage_get_lines(ro));
    file_storage_free(ro);

    FileStorage *rw = file_storage_new(dir, "state", FALSE);
    g_strfreev(file_storage_get_lines(rw));
    file_storage_free(rw);

    line = util_file_pop_line(path, &count);
    g_free(line);

    write_input(data, size);
    util_file_prepend_line(path, "http://example.org/ first", 5);
    g_strfreev(util_get_lines(path));

    unlink(path);
    vb.files[FILES_BOOKMARK] = vb.files[FILES_QUEUE] = NULL;
    g_free(query);
    g_free(text);
    return 0;
}
