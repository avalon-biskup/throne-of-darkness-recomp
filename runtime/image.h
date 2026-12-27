#pragma once
#include "recomp.h"
typedef struct { u32 iat; const char *dll, *name; u32 target; } rc_import;      /* target: its address when the DLL is translated too */
typedef struct { const char *file; u32 base, size, entry; } rc_module;          /* the program first, then its DLLs */
extern const rc_import rc_imports[]; extern const u32 rc_import_count;
extern const rc_module rc_modules[]; extern const u32 rc_module_count;
