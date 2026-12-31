#define __out _Out_
#include "d3d12umddi.h"
#undef __out
#include <garnet_gpu_abi.h>
#include <stdlib.h>
#include <string_view>
#ifdef GARNET_D12_COMPUTE
using Adapter = D3D12DDI_HADAPTER;
using Device = D3D12DDI_HDEVICE;
using Feature = D3D12DDI_FEATURE_0020;

#ifndef FAKE_RUNTIME
#include <stdio.h>
#include <bcrypt.h>
#ifndef GARNET_INSTALLED
#include "identity.inc"
#endif
extern "C" IMAGE_DOS_HEADER __ImageBase;
#ifdef TRITON_HOT_LOG
constexpr bool callTrace = true; // each call with its arguments: build.sh with HOT=1
#else
constexpr bool callTrace = false;
#endif
// HKLM\SOFTWARE\Garnet\D3D12: Off=1 leaves every program without this driver, Log=1 writes %TEMP%\d12-<program>.log.
static bool asked(const wchar_t *value) {
    DWORD v = 0, size = sizeof v;
    return RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Garnet\\D3D12", value, RRF_RT_REG_DWORD, nullptr, &v,
                        &size) == ERROR_SUCCESS &&
           v == 1;
}
static void trace(const char *fmt, ...) {
#ifdef GARNET_INSTALLED
    static const bool on = asked(L"Log");
    if (!on)
        return;
#endif
    char msg[1024];
    int n = snprintf(msg, sizeof msg, "pid=%lu ", GetCurrentProcessId());
    if (n < 0 || n >= int(sizeof msg) - 2)
        return;
    va_list ap;
    va_start(ap, fmt);
    int z = vsnprintf(msg + n, sizeof msg - n - 1, fmt, ap);
    va_end(ap);
    if (z < 0 || z >= int(sizeof msg) - n - 1)
        return;
    n += z;
    msg[n++] = '\n';
    msg[n] = 0;
    // One handle for the process: opening the file for each line took longer than the work traced.
    static const HANDLE f = [] {
        static wchar_t path[32768];
        DWORD len = GetModuleFileNameW(nullptr, path, 32768);
        auto base = len && len < 32768 ? wcsrchr(path, L'\\') : nullptr;
#ifdef GARNET_INSTALLED
        static wchar_t file[32768];
        DWORD at = GetTempPathW(32768, file);
        if (!base || !at || at >= 32768 || wcscat_s(file, L"d12-") || wcscat_s(file, base + 1) || wcscat_s(file, L".log") ||
            wcscpy_s(path, file))
            return INVALID_HANDLE_VALUE;
#else
        if (!base || wcscpy_s(base + 1, 32768 - (base + 1 - path), L"d12copy.log"))
            return INVALID_HANDLE_VALUE;
#endif
        return CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    }();
    if (f != INVALID_HANDLE_VALUE) {
        DWORD wrote;
        WriteFile(f, msg, n, &wrote, nullptr);
    }
}

#endif

#ifdef TRITON_HOT_LOG
// Diagnostic build: where a crash happened, as module and offset.
static LONG CALLBACK crashed(EXCEPTION_POINTERS *e) {
    auto r = e->ExceptionRecord;
    if (r->ExceptionCode != EXCEPTION_ACCESS_VIOLATION)
        return EXCEPTION_CONTINUE_SEARCH;
    trace("CRASH access %s %llx", r->ExceptionInformation[0] ? "write" : "read",
          (unsigned long long)r->ExceptionInformation[1]);
    void *at[24];
    unsigned n = RtlCaptureStackBackTrace(0, 24, at, nullptr);
    for (unsigned i = 0; i <= n; ++i) {
        auto p = i ? at[i - 1] : r->ExceptionAddress;
        HMODULE m = nullptr;
        char name[MAX_PATH] = "";
        GetModuleHandleExA(6 /* from address, no reference */, (const char *)p, &m);
        if (m)
            GetModuleFileNameA(m, name, sizeof name);
        auto base = strrchr(name, '\\');
        trace("  %s+%llx", base ? base + 1 : name, (unsigned long long)((char *)p - (char *)m));
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif
#ifndef GARNET_INSTALLED
static bool allowed(const wchar_t *path) {
    const wchar_t *base = path;
    for (auto cursor = path; *cursor; ++cursor)
        if (*cursor == L'\\' || *cursor == L'/')
            base = cursor + 1;
    for (auto c : L"d12copy.exe") {
        auto actual = *base++;
        if (actual >= L'A' && actual <= L'Z')
            actual += 32;
        if (actual != c)
            return false;
    }
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                           nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return false;
#ifdef FAKE_RUNTIME
    return match;
#else
    BYTE hash[32];
    DWORD got = 0;
    LARGE_INTEGER size{};
    auto data = (BYTE *)malloc(imageSize);
    bool ok = data && GetFileSizeEx(f, &size) && size.QuadPart == imageSize &&
              ReadFile(f, data, imageSize, &got, nullptr) && got == imageSize &&
              BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, data, got, hash, sizeof hash) == 0 &&
              !memcmp(hash, imageHash, sizeof hash);
    free(data);
    CloseHandle(f);
    return ok;
#endif
}
#endif
static HRESULT versions(Adapter, UINT32 *n, UINT64 *out) {
    if (!n)
        return E_INVALIDARG;
    if (out && !*n) {
        *n = 1;
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    }
    *n = 1;
    if (out)
        *out = D3D12DDI_SUPPORTED_0082; // the one revision Triton's tables are
    return S_OK;
}
#include <initguid.h>
#include <d3d12.h>
#include <bc250_vkd3d_engine.h>
#include <tu_umd.h>
#include "triton/translate/tritonCore12.h"
#include "triton/translate/tritonHostCaps.h"
#include "winsys.h"
extern "C" void triton_log_raw(const char *s) { trace("%s", s); }
// What the engine answers on this GPU ("engine D3D12_OPTIONS" lines of the log, phone-5-cube; OPTIONS2: phone-43-msaa). The runtime asks
// before there is a device, so this is a fixed copy: take it again when the engine or Turnip changes.
static triton_host_caps12 offered() {
    triton_host_caps12 h{};
    h.probed = TRUE;
    h.featureLevel = D3D_FEATURE_LEVEL_11_0; // 11_1 needs forced sample counts up to 16 and with a target; Turnip has 1, 2, 4 without
    h.have = TRITON_HC12_SHADER_MODEL;
    h.shaderModel.HighestShaderModel = D3D_SHADER_MODEL_6_5; // the engine's with Turnip's vkd3d profile; 0082 is refused without DXIL (Triton)
#define KNOWN(F, field, ...)                                                                             \
    {                                                                                                    \
        static const UINT v[] = {__VA_ARGS__};                                                           \
        static_assert(sizeof v == sizeof h.field);                                                       \
        memcpy(&h.field, v, sizeof v);                                                                   \
        h.have |= TRITON_HC12_##F;                                                                       \
    }
    KNOWN(OPTIONS, options, 0x0, 0x1, 0x2, 0x0, 0x3, 0x1, 0x1, 0x0, 0x2, 0x28, 0x0, 0x0, 0x0, 0x1, 0x2)
    KNOWN(OPTIONS1, options1, 0x1, 0x40, 0x80, 0x1000, 0x1, 0x1)
    KNOWN(OPTIONS2, options2, 0x1, 0x1)
    KNOWN(OPTIONS3, options3, 0x0, 0x1, 0xf, 0x2, 0x0)
    KNOWN(OPTIONS4, options4, 0x0, 0x0, 0x0)
    KNOWN(OPTIONS5, options5, 0x0, 0x0, 0x0)
    KNOWN(OPTIONS6, options6, 0x0, 0x0, 0x1, 0x0, 0x0)
    KNOWN(OPTIONS7, options7, 0x0, 0x0)
    KNOWN(OPTIONS9, options9, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0)
#undef KNOWN
    return h;
}
static HRESULT caps(Adapter, const D3D12DDIARG_GETCAPS *a) {
    if (!a)
        return E_INVALIDARG;
    auto p = a->pData;
    auto size = a->DataSize;
    if (!p || !size)
        return S_OK;
    HRESULT hr = S_OK;
    switch (unsigned(a->Type)) { // the kernel's facts are ours, the rest is the translation's to answer
    case D3D12DDICAPS_TYPE_MEMORY_ARCHITECTURE: {
        D3D12DDI_MEMORY_ARCHITECTURE_CAPS_0041 m{};
        m.UMA = m.IOCoherent = TRUE;
        memset(p, 0, size);
        memcpy(p, &m, size < sizeof m ? size : sizeof m);
        break;
    }
    case D3D12DDICAPS_TYPE_GPUVA_CAPS:
        memset(p, 0, size);
        if (size >= sizeof(UINT))
            *(UINT *)p = 31;
        break;
    default: {
        static const auto host = offered();
        static const triton_wa_config none{};
        hr = triton12GetCapsFromHost(&none, &host, a);
    }
    }
    auto v = (const UINT *)p;
    trace("GetCaps type=%u size=%u hr=%08lx %x %x %x %x %x %x", unsigned(a->Type), size, hr, size > 3 ? v[0] : 0,
          size > 7 ? v[1] : 0, size > 11 ? v[2] : 0, size > 15 ? v[3] : 0, size > 19 ? v[4] : 0,
          size > 23 ? v[5] : 0);
    return hr;
}
static HRESULT optional(Adapter, UINT32 *n, D3D12DDI_TABLE_REQUEST *) {
    trace("GetOptionalDDITables none");
    if (!n)
        return E_INVALIDARG;
    *n = 0;
    return S_OK;
}
template <size_t N> struct Name {
    char text[N];
    constexpr Name(const char (&s)[N]) {
        for (size_t i = 0; i < N; i++)
            text[i] = s[i];
    }
};
template <class T> static UINT64 bits(T v) {
    UINT64 n = 0;
    memcpy(&n, &v, sizeof(T) < 8 ? sizeof(T) : 8);
    return n;
}
template <class T, T fn, Name name> struct wrap;
template <class Ret, class First, class... Rest, Ret (*fn)(First, Rest...), Name name>
struct wrap<Ret (*)(First, Rest...), fn, name> {
    static Ret call(First h, Rest... a) {
        static_assert(sizeof...(a) < 16);
        {
            UINT64 v[16] = {bits(h), bits(a)...};
            trace("%s argc=%u %llx %llx %llx %llx %llx %llx %llx %llx %llx %llx %llx %llx %llx %llx %llx %llx",
                  name.text, unsigned(sizeof...(a) + 1), v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8],
                  v[9], v[10], v[11], v[12], v[13], v[14], v[15]);
        }
        Scope scope(owner(h));
        if constexpr (__is_same(Ret, HRESULT)) {
            auto hr = fn(h, a...);
            if (FAILED(hr))
                trace("%s hr=%08lx", name.text, hr);
            return hr;
        } else
            return fn(h, a...);
    }
};
#include "scope-table.h"
static HRESULT fill(Adapter adapter, D3D12DDI_TABLE_TYPE type, void *dst, SIZE_T bytes, UINT num,
                    D3D12DDI_HRTTABLE table) {
    if (!dst || !bytes)
        return S_OK;
    memset(dst, 0, bytes);
    if (type == D3D12DDI_TABLE_TYPE_DEVICE_CORE && bytes == sizeof(D3D12DDI_DEVICE_FUNCS_CORE_0080)) {
        D3D12DDI_DEVICE_FUNCS_CORE_0080 t{};
        triton12FillDeviceFuncs0080(&t);
        t.pfnCheckFormatSupport = CheckFormatSupport;
        t.pfnCheckMultisampleQualityLevels = CheckMultisampleQualityLevels;
        t.pfnCalcPrivateCommandQueueSize = [](Device, auto) -> SIZE_T { return sizeof(Q); };
        t.pfnCreateCommandQueue = CreateCommandQueue;
        t.pfnDestroyCommandQueue = DestroyCommandQueue;
        t.pfnCalcPrivateFenceSize = [](Device, auto) -> SIZE_T { return sizeof(F); };
        t.pfnCreateFence = CreateFence;
        t.pfnDestroyFence = DestroyFence;
        t.pfnCalcPrivateHeapAndResourceSizes = resourceSizes;
        t.pfnCreateHeapAndResource = CreateHeapAndResource;
        t.pfnDestroyHeapAndResource = DestroyHeapAndResource;
        t.pfnCalcPrivateOpenedHeapAndResourceSizes = openedSizes;
        t.pfnOpenHeapAndResource = OpenHeapAndResource;
        t.pfnMapHeap = MapHeap;
        t.pfnUnmapHeap = UnmapHeap;
        t.pfnMakeResident = MakeResident;
        t.pfnEvict = Evict;
        t.pfnCheckResourceAllocationHandle = CheckResourceAllocationHandle;
        t.pfnCheckResourceAllocationInfo = allocationInfo;
        t.pfnCheckExistingResourceAllocationInfo = existingInfo;
        t.pfnCheckSubresourceInfo = subresourceInfo;
        t.pfnGetDebugAllocationInfo = GetDebugAllocationInfo;
        t.pfnGetPresentPrivateDriverDataSize = [](Device, auto) -> UINT { return 0; };
        scopeTable(t);
        memcpy(dst, &t, sizeof t);
    } else if (type == D3D12DDI_TABLE_TYPE_COMMAND_LIST_3D && num < 2 &&
               bytes == sizeof(D3D12DDI_COMMAND_LIST_FUNCS_3D_0074)) {
        D3D12DDI_COMMAND_LIST_FUNCS_3D_0074 t{};
        triton12FillListFuncs0074(&t);
        t.pfnPresent = Present;
        scopeTable(t);
        get<A>(adapter)->table[num] = table;
        memcpy(dst, &t, sizeof t);
    } else if (type == D3D12DDI_TABLE_TYPE_COMMAND_QUEUE_3D &&
               bytes == sizeof(D3D12DDI_COMMAND_QUEUE_FUNCS_CORE_0001)) {
        D3D12DDI_COMMAND_QUEUE_FUNCS_CORE_0001 t{};
        t.pfnExecuteCommandLists = ExecuteCommandLists;
        t.pfnSignalFence = operation;
        t.pfnWaitForFence = operation;
        scopeTable(t);
        memcpy(dst, &t, sizeof t);
    } else if (type == D3D12DDI_TABLE_TYPE_DXGI)
        triton12FillDxgiFuncs((DXGI1_6_1_DDI_BASE_FUNCTIONS *)dst, bytes);
    else if (type == D3D12DDI_TABLE_TYPE_0020_EXTENDED_FEATURES &&
             bytes == sizeof(D3D12DDI_EXTENDED_FEATURES_FUNCS_0021))
        triton12FillExtendedFeaturesFuncs((D3D12DDI_EXTENDED_FEATURES_FUNCS_0021 *)dst);
    else
        trace("no slots for table type=%u size=%zu number=%u", unsigned(type), bytes, num);
    return S_OK;
}
static HRESULT closeAdapter(Adapter h) {
#ifdef TRITON_HOT_LOG
    if (auto handler = get<A>(h)->handler)
        RemoveVectoredExceptionHandler(handler);
#endif
    free(get<A>(h));
    trace("CloseAdapter");
    return S_OK;
}
#ifndef FAKE_RUNTIME
extern "C" __declspec(dllexport)
#endif
HRESULT APIENTRY OpenAdapter12(D3D12DDIARG_OPENADAPTER *a) {
#ifndef FAKE_RUNTIME
    wchar_t image[32768];
    DWORD n = GetModuleFileNameW(nullptr, image, 32768);
    if (!n || n >= 32768)
        return DXGI_ERROR_UNSUPPORTED;
#endif
#ifdef GARNET_INSTALLED
    if (asked(L"Off"))
#else
    if (!allowed(image) && !asked(L"AllowOtherPrograms"))
#endif
        return DXGI_ERROR_UNSUPPORTED;
    if (!a || !a->pAdapterFuncs) {
        trace("OpenAdapter12 invalid");
        return E_INVALIDARG;
    }
    trace("OpenAdapter12 arg=%p adapter=%p callbacks=%p funcs=%p", a, a->hRTAdapter.handle,
          a->pAdapterCallbacks, a->pAdapterFuncs);
#ifndef FAKE_RUNTIME
    if (GetModuleFileNameW((HMODULE)&__ImageBase, image, 32768))
        trace("UMD %ls", image);
#endif
    if (!a->pAdapterCallbacks || !a->pAdapterCallbacks->pfnQueryAdapterInfoCb)
        return DXGI_ERROR_UNSUPPORTED;
    gg_query_out info{};
    D3DDDICB_QUERYADAPTERINFO q{&info, sizeof info};
    HRESULT hr = a->pAdapterCallbacks->pfnQueryAdapterInfoCb(a->hRTAdapter.handle, &q);
    trace("QueryAdapterInfo hr=%08lx chip=%llx ABI=%u", hr, info.chip_id, info.h.version);
    if (FAILED(hr) || info.chip_id != 0x07010000 || info.h.size != sizeof info ||
        info.h.version != GG_ABI_VERSION || info.page_size != 4096 || info.va_start < 0x01000000 ||
        info.va_start >= GW_VA_END || info.va_size < 65536 || info.va_size > GW_VA_END - info.va_start ||
        !(info.flags & GG_CAP_COHERENT_NC) || (info.flags & GG_CAP_FAKE_GPU))
        return DXGI_ERROR_UNSUPPORTED;
    auto state = (A *)calloc(1, sizeof(A));
    if (!state)
        return E_OUTOFMEMORY;
    state->info = info;
#ifdef TRITON_HOT_LOG
    state->handler = AddVectoredExceptionHandler(1, crashed);
#endif
    a->hAdapter.pDrvPrivate = state;
#define ENTRY(f) wrap<decltype(&f), f, #f>::call
    *a->pAdapterFuncs = {ENTRY(calc), ENTRY(create),   ENTRY(closeAdapter), ENTRY(versions),
                         ENTRY(caps), ENTRY(optional), ENTRY(fill),         ENTRY(destroy)};
#undef ENTRY
    return S_OK;
}
#endif
