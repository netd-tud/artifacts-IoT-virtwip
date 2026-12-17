#include "builtin_helpers.h"
#include "custom_string.h"

/* memcpy, memmove and memset run natively on the host (femto builtin
 * helpers), which checks each range once against the flow's memory regions
 * instead of every access. The helpers return nothing, so these return the
 * pointer themselves. */

void *custom_memcpy(void *s1, const void *s2, size_t n)
{
    bpf_builtin_memcpy(s1, s2, n);
    return s1;
}

void *custom_memmove(void *s1, const void *s2, size_t n)
{
    bpf_builtin_memmove(s1, s2, n);
    return s1;
}

void *custom_memset(void *s, int c, size_t n)
{
    bpf_builtin_memset(s, c, n);
    return s;
}

/* custom_strncmp() and custom_strlen() are taken from picolibc */
int custom_strncmp(const char *s1, const char *s2, size_t n)
{
    if (n == 0) {
        return 0;
    }

    while (n-- != 0 && *s1 == *s2) {
        if (n == 0 || *s1 == '\0') {
            break;
        }
        s1++;
        s2++;
    }

    return (*(unsigned char *)s1) - (*(unsigned char *)s2);
}

size_t custom_strlen(const char *s)
{
    const char *start = s;
    while (*s) {
        s++;
    }
    return s - start;
}
