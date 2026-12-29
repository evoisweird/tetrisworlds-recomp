/* The few POSIX calls the port makes that Windows spells differently. */
#ifndef TW_COMPAT_H
#define TW_COMPAT_H
#include <stdlib.h>
#ifdef _WIN32
#include <stdint.h>
#include <unistd.h>
static inline char *realpath(const char *path, char *out)
{
    char *full = _fullpath(out, path, 4096);
    if (full && access(full, F_OK) != 0) {
        if (!out)
            free(full);
        return NULL;
    }
    return full;
}
static inline int setenv(const char *name, const char *value, int replace)
{
    return !replace && getenv(name) ? 0 : _putenv_s(name, value);
}
#endif
#endif
