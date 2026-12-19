#ifndef CATALOG_H
#define CATALOG_H
#include <stddef.h>
typedef struct { char repo[128], name[256], version[256]; } PackageRow;
int parse_sync(const char *line, PackageRow *row);
int parse_local(const char *line, PackageRow *row);
#endif
