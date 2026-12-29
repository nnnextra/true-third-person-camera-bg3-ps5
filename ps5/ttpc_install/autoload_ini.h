#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Return a newly allocated copy of a nexHEN plugins.ini text with
 * autoload_line present under [PPSA14002] (or already present under
 * [DEFAULT]). Existing content and comments are preserved. A bare
 * plugin_path line under [PPSA14002] is upgraded to autoload_line in place.
 * Returns NULL on allocation failure. *changed is 0 when the input already
 * has the autoload entry and the returned copy is identical.
 */
char *ttpc_ini_add_autoload(const char *in, size_t in_len,
                            const char *plugin_path, const char *autoload_line,
                            size_t *out_len, int *changed);

/* Remove any autoload_line entries under [PPSA14002] (used to clean up older installs). */
char *ttpc_ini_remove_autoload(const char *in, size_t in_len,
                               const char *autoload_line,
                               size_t *out_len, int *changed);

/* Add payload_name?autoload to a nexHEN payloads.ini text (one payload per line).
 * If payload_name is already listed without autoload, that line becomes payload_name?autoload. */
char *ttpc_payloads_ini_add_autoload(const char *in, size_t in_len,
                                     const char *payload_name,
                                     size_t *out_len, int *changed);

#ifdef __cplusplus
}
#endif
