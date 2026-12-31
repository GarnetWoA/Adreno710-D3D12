static thread_local D *active;
struct Scope {
    D *saved = active;
    Scope(D *d) { active = d; }
    ~Scope() { active = saved; }
};
template <class T> static D *owner(T) { return nullptr; }
static D *owner(Device h) { return get<D>(h); }
static D *owner(List h) {
    auto l = get<TRITON12_LIST>(h);
    return l ? reinterpret_cast<D *>(l->pDev) : nullptr;
}
static D *owner(Queue h) {
    auto q = get<Q>(h);
    return q ? q->d : nullptr;
}
template <class T> static void releaseCOM(T *&p) {
    if (p) {
        p->lpVtbl->Release(p);
        p = nullptr;
    }
}
#define COM(o, f, ...) ((o)->lpVtbl->f(o __VA_OPT__(, ) __VA_ARGS__))
#define IID_OUT(T, p) IID_##T, reinterpret_cast<void **>(&(p))
static HRESULT privateAlloc(HANDLE h, D3DDDICB_ALLOCATE *p) {
    D *d = active;
    if (!d || h != d->rt.handle || p->NumAllocations != 1 || !p->pAllocationInfo2 || p->hResource)
        return E_INVALIDARG;
    D3D12DDI_ALLOCATION_INFO_0022 i{};
    i.pPrivateDriverData = p->pAllocationInfo2->pPrivateDriverData;
    i.PrivateDriverDataSize = p->pAllocationInfo2->PrivateDriverDataSize;
    D3D12DDICB_ALLOCATE_0022 a{};
    a.NumAllocations = 1;
    a.pAllocationInfo = &i;
    HRESULT hr = d->c->pfnAllocateCb(d->rt, &a);
    trace("private allocate id=%x hr=%08lx", i.hAllocation, hr);
    p->pAllocationInfo2->hAllocation = i.hAllocation;
    return hr;
}
static HRESULT privateFree(HANDLE h, const D3DDDICB_DEALLOCATE2 *p) {
    D *d = active;
    if (!d || h != d->rt.handle || p->NumAllocations != 1 || !p->HandleList || p->hResource)
        return E_INVALIDARG;
    D3D12DDICB_DEALLOCATE_0022 a{nullptr, 1, p->HandleList};
    HRESULT hr = d->c->pfnDeallocateCb(d->rt, &a);
    trace("private free id=%x hr=%08lx", *p->HandleList, hr);
    return hr;
}
static HRESULT submitKT(HANDLE h, const D3DDDICB_SUBMITCOMMAND *p) {
    D *d = active;
    if (!d || h != d->rt.handle || p->BroadcastContextCount != 1)
        return E_INVALIDARG;
    HANDLE ctx = p->BroadcastContext[0];
    bool known = ctx && ctx == d->internal;
    for (auto q : d->q)
        known |= ctx && q && ctx == q->context;
    if (!known)
        return E_INVALIDARG;
    HRESULT hr = d->k->pfnSubmitCommandCb(h, p);
    if (callTrace || FAILED(hr))
        trace("SubmitCommand ctx=%p bytes=%u hr=%08lx", ctx, p->CommandLength, hr);
    return hr;
}
static bool knownQueue(D *d, void *cookie) {
    for (auto q : d->q)
        if (cookie == q)
            return true;
    return !cookie; // the engine's own
}
static HRESULT bindQueue(void *shell, void *cookie, VkQueue queue) {
    auto d = (D *)shell;
    if (active != d || !knownQueue(d, cookie) || !d->queues.bind)
        return E_INVALIDARG;
    HANDLE ctx = cookie ? ((Q *)cookie)->context : d->internal;
    HRESULT hr = d->queues.bind(d->runtime.state, queue, ctx);
    trace("bind cookie=%p queue=%p ctx=%p hr=%08lx", cookie, queue, ctx, hr);
    return hr;
}
static void unbindQueue(void *shell, void *cookie, VkQueue queue) {
    auto d = (D *)shell;
    if (active != d || !knownQueue(d, cookie) || !d->queues.unbind) {
        d->lost = true;
        return;
    }
    HANDLE ctx = cookie ? ((Q *)cookie)->context : d->internal;
    HRESULT hr = d->queues.unbind(d->runtime.state, queue, ctx);
    trace("unbind cookie=%p queue=%p ctx=%p hr=%08lx", cookie, queue, ctx, hr);
    if (FAILED(hr))
        d->lost = true;
}
static VkResult VKAPI_CALL hosted(const VkInstanceCreateInfo *a, const VkAllocationCallbacks *cb,
                                  VkInstance *out) {
    auto d = active;
    if (!d || !d->gipa || d->runtime.state)
        return VK_ERROR_INITIALIZATION_FAILED;
    auto fn = (PFN_vkCreateInstance)d->gipa(nullptr, "vkCreateInstance");
    if (!fn)
        return VK_ERROR_INITIALIZATION_FAILED;
    auto desc = *a;
    d->queues.pNext = desc.pNext;
    desc.pNext = &d->runtime;
    auto r = fn(&desc, cb, out);
    d->queues.pNext = nullptr;
    trace("vkCreateInstance %d", int(r));
    return r;
}
static PFN_vkVoidFunction VKAPI_CALL entry(VkInstance i, const char *name) {
    if (!strcmp(name, "vkCreateInstance"))
        return (PFN_vkVoidFunction)hosted;
    return active ? active->gipa(i, name) : nullptr;
}
static void dumpCaps(const char *name, HRESULT hr, const void *p, size_t n) {
    char text[600] = "";
    for (size_t i = 0, at = 0; i < n / 4; ++i)
        at += snprintf(text + at, sizeof text - at, " %x", ((const UINT *)p)[i]);
    trace("engine %s hr=%08lx%s", name, hr, text);
}
#ifdef FAKE_RUNTIME
static HRESULT load(D *, LUID *);
#else
static HMODULE adjacent(const wchar_t *file) {
    wchar_t path[32768];
    DWORD n = GetModuleFileNameW((HMODULE)&__ImageBase, path, 32768);
    if (!n || n >= 32768)
        return nullptr;
    auto p = wcsrchr(path, L'\\');
    if (!p || wcscpy_s(p + 1, 32768 - (p + 1 - path), file))
        return nullptr;
    HMODULE m =
        LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    trace("load %ls %p err=%lu", file, m, GetLastError());
    return m;
}
// The adapter whose D3D12 driver is this DLL: the DDI does not tell which one it is.
static bool ourAdapter(LUID *id) {
    HMODULE gdi = LoadLibraryExW(L"gdi32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto list = (decltype(&D3DKMTEnumAdapters))GetProcAddress(gdi, "D3DKMTEnumAdapters");
    auto query = (decltype(&D3DKMTQueryAdapterInfo))GetProcAddress(gdi, "D3DKMTQueryAdapterInfo");
    auto close = (decltype(&D3DKMTCloseAdapter))GetProcAddress(gdi, "D3DKMTCloseAdapter");
    static wchar_t self[32768];
    DWORD n = GetModuleFileNameW((HMODULE)&__ImageBase, self, 32768);
    D3DKMT_ENUMADAPTERS all{};
    if (!list || !query || !close || !n || n >= 32768 || list(&all) < 0)
        return false;
    bool found = false;
    for (UINT i = 0; i < all.NumAdapters; ++i) {
        D3DKMT_UMDFILENAMEINFO name{};
        name.Version = KMTUMDVERSION_DX12;
        D3DKMT_QUERYADAPTERINFO q{};
        q.hAdapter = all.Adapters[i].hAdapter;
        q.Type = KMTQAITYPE_UMDRIVERNAME;
        q.pPrivateDriverData = &name;
        q.PrivateDriverDataSize = sizeof name;
        if (!found && query(&q) >= 0 && !_wcsicmp(name.UmdFileName, self)) {
            *id = all.Adapters[i].AdapterLuid;
            found = true;
        }
        D3DKMT_CLOSEADAPTER c{all.Adapters[i].hAdapter};
        close(&c);
    }
    return found;
}
static HRESULT load(D *d, LUID *id) {
    if (!ourAdapter(id))
        return E_NOINTERFACE;
    trace("adapter luid=%08lx:%08lx", id->HighPart, id->LowPart);
#ifdef GARNET_INSTALLED
    d->icd = adjacent(L"garnet_d3d12vk.dll"); // the package's own Turnip has no hosted queues yet
#else
    d->icd = adjacent(L"libvulkan_freedreno.dll");
#endif
    d->engine = adjacent(L"amdgpu_wddm_vkd3d.dll");
    if (!d->icd || !d->engine)
        return E_FAIL;
    d->gipa = (PFN_vkGetInstanceProcAddr)GetProcAddress(d->icd, "vk_icdGetInstanceProcAddr");
    d->serialize = (decltype(d->serialize))GetProcAddress(GetModuleHandleW(L"d3d12.dll"),
                                                          "D3D12SerializeVersionedRootSignature");
    auto api = (PFN_BC250_VKD3D_ENGINE_GET_FUNCS)GetProcAddress(d->engine, BC250_VKD3D_ENGINE_GET_FUNCS_NAME);
    if (!api || !d->gipa || !d->serialize)
        return E_NOINTERFACE;
    d->api.Size = sizeof d->api;
    return api(BC250_VKD3D_ENGINE_ABI_VERSION, &d->api);
}
#endif
static HRESULT boot(D *d) {
    Scope scope(d);
    LUID id{};
    HRESULT hr = load(d, &id);
    trace("engine load hr=%08lx LUID=%lx:%lx", hr, id.HighPart, id.LowPart);
    if (FAILED(hr))
        return hr;
    D3DDDICB_CREATECONTEXTVIRTUAL c{};
    c.EngineAffinity = 1;
    hr = d->k->pfnCreateContextVirtualCb(d->rt.handle, &c);
    trace("KT context=%p hr=%08lx", c.hContext, hr);
    if (FAILED(hr))
        return hr;
    if (!(d->internal = c.hContext))
        return E_FAIL;
    d->callbacks = *d->k;
    d->callbacks.pfnAllocateCb = privateAlloc;
    d->callbacks.pfnDeallocate2Cb = privateFree;
    d->callbacks.pfnSubmitCommandCb = submitKT;
    d->queues.sType = GARNET_STYPE_QUEUES;
    memcpy(&d->queues.luid, &id, 8);
    d->runtime = {GARNET_STYPE_RUNTIME,
                  &d->queues,
                  GARNET_UMD_VERSION,
                  d->rt.handle,
                  &d->callbacks,
                  d->a->info,
                  [](const garnet_umd_runtime *r, const char *name) -> int {
                      bool ok = active && r == &active->runtime;
                      if (!ok && name)
                          trace("outside DDI %s", name);
                      return ok;
                  }};
    d->runtime.trace = [](uint64_t, const char *op, uint32_t h, uint64_t va, uint64_t n, uint64_t seq) {
        trace("tu %s id=%x va=%llx n=%llu seq=%llu", op, h, va, n, seq);
    };
    d->services = {sizeof d->services, d, bindQueue, unbindQueue};
    BC250_VKD3D_DEVICE_CREATE_INFO ci{
        sizeof ci,    BC250_VKD3D_ENGINE_ABI_VERSION,   entry,
        id,           D3D_FEATURE_LEVEL_11_0,           BC250_VKD3D_QUEUE_MODE_INLINE,
        &d->services, BC250_VKD3D_INSTANCE_MODE_PRIVATE};
    hr = d->api.CreateDevice(&ci, IID_OUT(ID3D12Device, d->dev));
    trace("engine CreateDevice hr=%08lx", hr);
    if (FAILED(hr))
        return hr;
    hr = COM(d->dev, QueryInterface, IID_OUT(ID3D12Device14, d->triton.pDev));
    if (FAILED(hr))
        return hr;
    // For the log, as words: the source of host-caps.inc.
#define DUMP(F, T)                                                                                       \
    {                                                                                                    \
        D3D12_FEATURE_DATA_##T o{};                                                                      \
        dumpCaps(#T, COM(d->dev, CheckFeatureSupport, D3D12_FEATURE_##F, &o, sizeof o), &o, sizeof o);   \
    }
    DUMP(D3D12_OPTIONS, D3D12_OPTIONS)
    DUMP(D3D12_OPTIONS1, D3D12_OPTIONS1)
    DUMP(D3D12_OPTIONS2, D3D12_OPTIONS2)
    DUMP(D3D12_OPTIONS3, D3D12_OPTIONS3)
    DUMP(D3D12_OPTIONS4, D3D12_OPTIONS4)
    DUMP(D3D12_OPTIONS5, D3D12_OPTIONS5)
    DUMP(D3D12_OPTIONS6, D3D12_OPTIONS6)
    DUMP(D3D12_OPTIONS7, D3D12_OPTIONS7)
    DUMP(D3D12_OPTIONS9, D3D12_OPTIONS9)
    DUMP(D3D12_OPTIONS11, D3D12_OPTIONS11)
#undef DUMP
    d->triton.hRTDevice = d->rt;
    d->triton.pUMCallbacks = d->c;
    d->triton.pfnSerializeVersionedRootSignature = d->serialize;
    InitializeCriticalSection(&d->triton.ScratchLock);
    VkInstance inst;
    VkPhysicalDevice gpu;
    UINT family;
    hr = d->api.GetVulkanHandles(d->dev, &inst, &gpu, &d->vk, &family);
    if (FAILED(hr))
        return hr;
    auto proc = (PFN_vkGetDeviceProcAddr)entry(inst, "vkGetDeviceProcAddr");
    if (!proc)
        return E_FAIL;
    d->alloc = (PFN_vkAllocateMemory)proc(d->vk, "vkAllocateMemory");
    d->freeVk = (PFN_vkFreeMemory)proc(d->vk, "vkFreeMemory");
    return d->alloc && d->freeVk && d->runtime.detach && d->runtime.lost ? S_OK : E_FAIL;
}
static void shutdown(D *d) {
    Scope scope(d);
    if (d->triton.pDev) {
        t12ShadowDeviceFini(&d->triton);
        for (auto &pool : d->triton.pScratchAlloc)
            releaseCOM(pool);
        DeleteCriticalSection(&d->triton.ScratchLock);
    }
    releaseCOM(d->triton.pDev);
    if (d->dev && COM(d->dev, Release)) {
        trace("engine device leaked");
        d->error();
        return;
    }
    if (d->runtime.state && d->runtime.shutdown)
        d->runtime.shutdown(d->runtime.state);
    if (d->internal && !d->lost) {
        D3DDDICB_DESTROYCONTEXT c{d->internal};
        d->cleanup(d->k->pfnDestroyContextCb(d->rt.handle, &c));
    }
#ifndef FAKE_RUNTIME
    if (d->engine)
        FreeLibrary(d->engine);
    if (d->icd)
        FreeLibrary(d->icd);
#endif
}
