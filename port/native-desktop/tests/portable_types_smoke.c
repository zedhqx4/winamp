#include "foundation/types.h"

#include <stdint.h>

_Static_assert(sizeof(ARGB32) == 4, "ARGB32 must remain 32-bit on LP64");
_Static_assert(sizeof(RGB32) == 4, "RGB32 must remain 32-bit on LP64");
_Static_assert(sizeof(ARGB24) == 4, "ARGB24 storage type must remain 32-bit");
_Static_assert(sizeof(FOURCC) == 4, "FOURCC must remain 32-bit");
_Static_assert(sizeof(ARGB16) == 2, "ARGB16 must remain 16-bit");
_Static_assert(sizeof(GUID) == 16, "GUID must remain 16 bytes");
_Static_assert(sizeof(nsfilename_char_t) == 1, "Native filenames must remain byte strings");

int main(void)
{
    RGB32 pixel = UINT32_C(0xAABBCCDD);
    GUID id = {0, 0, 0, {0}};
    return (pixel == UINT32_C(0xAABBCCDD) && id.Data1 == 0) ? 0 : 1;
}
