#include "catalog.h"
#include <ctype.h>
#include <string.h>
static int word(const char **p, char *out, size_t cap) {
    while (isspace((unsigned char)**p)) ++*p;
    const char *start = *p;
    while (**p && !isspace((unsigned char)**p)) ++*p;
    size_t len = (size_t)(*p - start);
    if (!len || len >= cap) return 0;
    memcpy(out, start, len); out[len] = 0;
    return 1;
}
int parse_sync(const char *line, PackageRow *row) {
    memset(row, 0, sizeof(*row));
    return word(&line,row->repo,sizeof row->repo) &&
           word(&line,row->name,sizeof row->name) &&
           word(&line,row->version,sizeof row->version);
}
int parse_local(const char *line, PackageRow *row) {
    memset(row, 0, sizeof(*row));
    strcpy(row->repo, "local");
    return word(&line,row->name,sizeof row->name) &&
           word(&line,row->version,sizeof row->version);
}
