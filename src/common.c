#include "common.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

void die_msg(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}

bool parse_int(const char *str, int *out) {
    if (str == NULL || *str == '\0') {
        return false;
    }
    if (isspace((unsigned char)str[0])) {
        return false;
    }
    char *end = NULL;
    errno = 0;
    long val = strtol(str, &end, 10);
    if (errno == ERANGE || end == str || *end != '\0') {
        return false;
    }
    if (val < INT_MIN || val > INT_MAX) {
        return false;
    }
    *out = (int)val;
    return true;
}
