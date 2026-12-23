// FNV-Domovoi. Copyright (c) 2026 joschi127. zlib licence, see LICENSE.
//
// The few xNVSE helpers its headers need but that live in xNVSE's own sources (which this plugin does not compile).

#include <cstring>

namespace
{
    void* GameHeapAllocate(unsigned size)
    {
        // FormHeap_Allocate of FalloutNV.exe 1.4.0.525
        return reinterpret_cast<void*(__cdecl*)(unsigned)>(0x00401000)(size);
    }
}

// Copies of array elements (NVSEArrayVarInterface::Element) own their strings on the game heap, as in xNVSE
char* CopyCString(const char* src)
{
    unsigned size = src ? static_cast<unsigned>(std::strlen(src)) : 0;
    char* result = static_cast<char*>(GameHeapAllocate(size + 1));
    if (size)
        std::memcpy(result, src, size);
    result[size] = 0;
    return result;
}
