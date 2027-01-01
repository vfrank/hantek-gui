#define _POSIX_C_SOURCE 200809L
#include "app_storage.h"

#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static bool file_error(GError **error, int code, const char *path)
{
    g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(code),
        "Cannot migrate '%s': %s", path, g_strerror(code));
    return false;
}

bool app_storage_migrate_file(const char *legacy, const char *destination,
    GError **error)
{
    if (!legacy || !*legacy || !destination || !*destination)
        return file_error(error, EINVAL, "invalid path");

    struct stat st;
    /* lstat also protects an existing dangling symbolic link. */
    if (lstat(destination, &st) == 0)
        return true;
    if (errno != ENOENT)
        return file_error(error, errno, destination);

    if (stat(legacy, &st) != 0) {
        if (errno == ENOENT)
            return true;
        return file_error(error, errno, legacy);
    }
    if (!S_ISREG(st.st_mode))
        return file_error(error, EINVAL, legacy);

    char *contents = NULL;
    gsize length = 0;
    if (!g_file_get_contents(legacy, &contents, &length, error))
        return false;

    char *directory = g_path_get_dirname(destination);
    bool ok = true;
    if (g_mkdir_with_parents(directory, 0700) != 0)
        ok = file_error(error, errno, directory);
    g_free(directory);

    if (ok) {
        /* Stage in the target directory, then publish with link(), which
         * atomically refuses to overwrite even during concurrent startups.
         */
        char *temporary = g_strdup_printf("%s.migrate-XXXXXX", destination);
        int fd = g_mkstemp(temporary);
        if (fd < 0) {
            ok = file_error(error, errno, temporary);
        } else {
            gsize offset = 0;
            while (ok && offset < length) {
                /* Limit each write to a comfortably representable size. */
                gsize chunk = length - offset;
                if (chunk > 65536)
                    chunk = 65536;
                ssize_t written = write(fd, contents + offset, chunk);
                if (written > 0)
                    offset += (gsize)written;
                else if (written < 0 && errno == EINTR)
                    continue;
                else
                    ok = file_error(error, written == 0 ? EIO : errno, temporary);
            }
            if (ok && fsync(fd) != 0)
                ok = file_error(error, errno, temporary);
            if (close(fd) != 0 && ok)
                ok = file_error(error, errno, temporary);

            if (ok && link(temporary, destination) != 0 && errno != EEXIST)
                ok = file_error(error, errno, destination);
            unlink(temporary);
        }
        g_free(temporary);
    }

    g_free(contents);
    return ok;
}
