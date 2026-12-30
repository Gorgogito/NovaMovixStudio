#include "GpuMemory.h"

#ifdef _WIN32
#include <windows.h>
#include <dxgi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <wrl/client.h>

#include <cwchar>
#include <string>
#include <vector>
#endif

namespace movix::ai {

#ifdef _WIN32

std::optional<GpuMemory> gpuMemory()
{
    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
        return std::nullopt;
    DXGI_ADAPTER_DESC1 best{};
    Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
    for (UINT i = 0; factory->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf()) == S_OK; ++i) {
        DXGI_ADAPTER_DESC1 d{};
        if (SUCCEEDED(adapter->GetDesc1(&d)) && !(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && d.DedicatedVideoMemory > best.DedicatedVideoMemory)
            best = d;
    }
    if (best.DedicatedVideoMemory < (1ull << 30))
        return std::nullopt; // integrada: usa la memoria del sistema

    // DXGI solo cuenta este proceso; los contadores de Windows, todos.
    PDH_HQUERY query = nullptr;
    if (PdhOpenQueryW(nullptr, 0, &query) != ERROR_SUCCESS)
        return std::nullopt;
    std::optional<GpuMemory> result;
    PDH_HCOUNTER counter = nullptr;
    if (PdhAddEnglishCounterW(query, L"\\GPU Adapter Memory(*)\\Dedicated Usage", 0, &counter) == ERROR_SUCCESS
        && PdhCollectQueryData(query) == ERROR_SUCCESS) {
        DWORD bytes = 0, count = 0;
        if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_LARGE, &bytes, &count, nullptr) == static_cast<PDH_STATUS>(PDH_MORE_DATA)) {
            std::vector<std::byte> buffer(bytes);
            auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buffer.data());
            if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_LARGE, &bytes, &count, items) == ERROR_SUCCESS) {
                wchar_t luid[64];
                std::swprintf(luid, 64, L"luid_0x%08X_0x%08X", unsigned(best.AdapterLuid.HighPart), unsigned(best.AdapterLuid.LowPart));
                for (DWORD i = 0; i < count; ++i) {
                    if (_wcsnicmp(items[i].szName, luid, std::wcslen(luid)) != 0)
                        continue;
                    if (!result)
                        result = GpuMemory{int64_t(best.DedicatedVideoMemory), 0};
                    result->used += items[i].FmtValue.largeValue;
                }
            }
        }
    }
    PdhCloseQuery(query);
    return result;
}

#else

std::optional<GpuMemory> gpuMemory()
{
    return std::nullopt;
}

#endif

} // namespace movix::ai
