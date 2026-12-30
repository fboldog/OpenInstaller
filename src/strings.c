/* Text table and catalog access.  SPDX-License-Identifier: MIT */
#include "installer.h"

#define STR(id, text) text,
static const char *const builtin[] = { STRINGS };
#undef STR

static struct Catalog *cat;

const char *S(int id)
{
    if (cat) return (const char *)GetCatalogStr(cat, id, (STRPTR)builtin[id]);
    return builtin[id];
}

void openCatalog(const char *language)
{
    if (!LocaleBase) return;
    cat = OpenCatalog(NULL, "OpenInstaller.catalog", OC_BuiltInLanguage, (ULONG)"english",
                      OC_Version, VERSION,
                      language ? OC_Language : TAG_IGNORE, (ULONG)language, TAG_DONE);
}

void closeCatalog(void)
{
    if (cat) CloseCatalog(cat);
    cat = NULL;
}
