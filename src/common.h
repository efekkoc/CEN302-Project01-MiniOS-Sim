#ifndef MINIOS_COMMON_H
#define MINIOS_COMMON_H

#include <stdbool.h>
#include <stddef.h>

/* Print a single-line error message to stderr. */
void die_msg(const char *fmt, ...);

/* Parse a strict base-10 integer. Returns true on success. */
bool parse_int(const char *str, int *out);

#endif /* MINIOS_COMMON_H */
