#pragma once

#include <windows.h>
#include <objbase.h>

// Initialises COM once for the calling thread. Worker threads never uninitialise it:
// doing so from a thread_local destructor would run under the loader lock.
inline void ensureCom()
{
    thread_local const HRESULT hr =
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    (void)hr;
}
