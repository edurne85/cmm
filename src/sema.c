#include "ccm.h"
Sym *lookup(const char *nm){ Scope *s=NULL; extern Scope *curscope; return find(curscope,nm); }
