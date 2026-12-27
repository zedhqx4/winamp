#include "OUT.H"
#include "IN2.H"
#include "DSP.H"
#include "GEN.H"

#include <stddef.h>

_Static_assert(OUT_VER == 0x10, "Output ABI version changed");
_Static_assert(IN_VER == 0x101, "Input ABI version changed");
_Static_assert(GPPHDR_VER == 0x10, "General plugin ABI version changed");
_Static_assert(DSP_HDRVER == 0x20, "DSP ABI version changed");
_Static_assert(sizeof(((Out_Module *)0)->id) == sizeof(intptr_t), "Output module id width changed");
_Static_assert(offsetof(Out_Module, Config) > offsetof(Out_Module, hDllInstance), "Output ABI field order changed");
_Static_assert(offsetof(In_Module, Play) > offsetof(In_Module, IsOurFile), "Input ABI field order changed");
_Static_assert(offsetof(winampDSPModule, ModifySamples) > offsetof(winampDSPModule, Init), "DSP ABI field order changed");
_Static_assert(offsetof(winampGeneralPurposePlugin, quit) > offsetof(winampGeneralPurposePlugin, config), "General plugin ABI field order changed");

int main(void)
{
    return 0;
}
