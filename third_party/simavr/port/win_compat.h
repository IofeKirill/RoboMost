#pragma once
/* Windows C runtimes lack BSD strsep. */
#include <string.h>
#ifdef _MSC_VER
#define strdup _strdup
#endif

static inline char *robomost_strsep(char **text, const char *delim) {
 if (!text || !*text) return NULL;
 char *start=*text; char *end=start+strcspn(start,delim);
 if (*end) { *end=0; *text=end+1; } else *text=NULL;
 return start;
}
#define strsep robomost_strsep
