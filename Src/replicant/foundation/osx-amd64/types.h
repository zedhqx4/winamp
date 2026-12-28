#pragma once

#include <stddef.h>
#include <stdint.h>
#include <inttypes.h>
#include <wchar.h>
#include <sys/types.h>
#include <sys/socket.h>

typedef unsigned int UINT;
typedef signed int SINT;
typedef uint8_t UCHAR;
typedef int8_t SCHAR;

// Windows LLP64 stores these color/pixel words in 32-bit unsigned long.
// Keep their ABI width fixed on LP64 Linux/macOS as well.
typedef uint32_t ARGB32;
typedef uint32_t RGB32;
typedef uint32_t ARGB24;
typedef uint32_t RGB24;
typedef uint16_t ARGB16;
typedef uint16_t RGB16;
typedef uint32_t FOURCC;

typedef wchar_t nsxml_char_t;
typedef wchar_t ns_char_t;
typedef char nsfilename_char_t;

#ifndef GUID_DEFINED
#define GUID_DEFINED
typedef struct _GUID {
    uint32_t Data1;
    uint16_t Data2;
    uint16_t Data3;
    uint8_t Data4[8];
} GUID;
#endif

typedef intptr_t intptr2_t;

#ifdef __cplusplus
#ifndef GUID_EQUALS_DEFINED
#define GUID_EQUALS_DEFINED
inline bool operator==(const GUID &a, const GUID &b)
{
    return a.Data1 == b.Data1 && a.Data2 == b.Data2 && a.Data3 == b.Data3
        && a.Data4[0] == b.Data4[0] && a.Data4[1] == b.Data4[1]
        && a.Data4[2] == b.Data4[2] && a.Data4[3] == b.Data4[3]
        && a.Data4[4] == b.Data4[4] && a.Data4[5] == b.Data4[5]
        && a.Data4[6] == b.Data4[6] && a.Data4[7] == b.Data4[7];
}
inline bool operator!=(const GUID &a, const GUID &b)
{
    return !(a == b);
}
#endif
#ifndef REFGUID
#define REFGUID const GUID &
#endif
#endif
