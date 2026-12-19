#include "catalog.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    PackageRow p;
    assert(parse_sync("core linux 6.18.1.arch1-1 [installed: 6.18.0.arch1-1]",&p));
    assert(!strcmp(p.repo,"core") && !strcmp(p.name,"linux") && !strcmp(p.version,"6.18.1.arch1-1"));
    assert(parse_sync("extra\tgtk4\t1:4.22.0-1",&p));
    assert(!strcmp(p.version,"1:4.22.0-1"));
    assert(parse_local("custom-package 1.0-3",&p));
    assert(!strcmp(p.repo,"local") && !strcmp(p.name,"custom-package"));
    assert(!parse_sync("",&p)); assert(!parse_sync("extra firefox",&p));
    char longword[400]; memset(longword,'x',399); longword[399]=0;
    assert(!parse_sync(longword,&p));
    puts("catalog parser: all tests passed");
}
