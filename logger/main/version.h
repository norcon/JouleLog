#pragma once
#include <stdbool.h>
#include <stdio.h>

// "1.2.3"; false if either is not a version number
static inline bool version_newer(const char *candidate, const char *current)
{
    unsigned a[3], b[3];
    if (sscanf(candidate, "%u.%u.%u", &a[0], &a[1], &a[2]) != 3) return false;
    if (sscanf(current, "%u.%u.%u", &b[0], &b[1], &b[2]) != 3) return false;
    for (int i = 0; i < 3; i++)
        if (a[i] != b[i]) return a[i] > b[i];
    return false;
}
