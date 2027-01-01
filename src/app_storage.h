#ifndef APP_STORAGE_H
#define APP_STORAGE_H

#include <stdbool.h>
#include <glib.h>

#define SCOPE_APP_DIRECTORY "scope-gui"
#define SCOPE_LEGACY_DIRECTORY "hantek-gui"

/* Copy a legacy file only if the destination does not exist.
 * Missing legacy file is normal. Existing destination always wins.
 * Never remove the original or publish a partially written copy.
 */
bool app_storage_migrate_file(const char *legacy, const char *destination,
    GError **error);

#endif
