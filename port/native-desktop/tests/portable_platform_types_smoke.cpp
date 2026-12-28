#include "bfc/platform/types.h"
#include "foundation/types.h"
#include "foundation/guid.h"

static_assert(sizeof(DWORD) == 4, "Win32-compatible DWORD must remain 32-bit");
static_assert(sizeof(LONG) == 4, "Win32-compatible LONG must remain 32-bit");
static_assert(sizeof(COLORREF) == 4, "COLORREF must remain 32-bit");
static_assert(sizeof(WPARAM) == sizeof(void *), "WPARAM must be pointer-sized");
static_assert(sizeof(LPARAM) == sizeof(void *), "LPARAM must be pointer-sized");

int main()
{
    const GUID a = {1, 2, 3, {4, 5, 6, 7, 8, 9, 10, 11}};
    const GUID b = a;
    return (a == b && !(a != b)) ? 0 : 1;
}
