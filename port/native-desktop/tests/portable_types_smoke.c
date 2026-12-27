#include "foundation/types.h"
#include "foundation/guid.h"

#include <stdint.h>

#if defined(LINUX)
#include "bfc/platform/types.h"
#endif

_Static_assert(sizeof(ARGB32) == 4, "ARGB32 must remain 32-bit on LP64");
_Static_assert(sizeof(RGB32) == 4, "RGB32 must remain 32-bit on LP64");
_Static_assert(sizeof(ARGB24) == 4, "ARGB24 storage type must remain 32-bit");
_Static_assert(sizeof(FOURCC) == 4, "FOURCC must remain 32-bit");
_Static_assert(sizeof(ARGB16) == 2, "ARGB16 must remain 16-bit");
_Static_assert(sizeof(GUID) == 16, "GUID must remain 16 bytes");

#if defined(LINUX)
_Static_assert(sizeof(DWORD) == 4, "Win32-compatible DWORD must remain 32-bit");
_Static_assert(sizeof(LONG) == 4, "Win32-compatible LONG must remain 32-bit");
_Static_assert(sizeof(COLORREF) == 4, "COLORREF must remain 32-bit");
_Static_assert(sizeof(WPARAM) == sizeof(void *), "WPARAM must be pointer-sized");
_Static_assert(sizeof(LPARAM) == sizeof(void *), "LPARAM must be pointer-sized");
#endif

int main(void)
{
    RGB32 pixel = UINT32_C(0xAABBCCDD);
    GUID id = {0, 0, 0, {0}};
    return (pixel == UINT32_C(0xAABBCCDD) && id.Data1 == 0) ? 0 : 1;
}
