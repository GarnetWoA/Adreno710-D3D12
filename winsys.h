#include "drivers/garnet-wddm/garnet_wddm_abi.h"
#include "drivers/garnet-wddm/surface.h"
using Core = D3D12DDI_CORELAYER_DEVICECALLBACKS_0022;
using Queue = D3D12DDI_HCOMMANDQUEUE;
using List = D3D12DDI_HCOMMANDLIST;
using Heap = D3D12DDI_HHEAP;
using Resource = D3D12DDI_HRESOURCE;
using Desc = D3D12DDIARG_CREATERESOURCE_0003;
using Fence = D3D12DDI_HFENCE;
using KHandle = D3DKMT_HANDLE;
struct A {
#ifdef TRITON_HOT_LOG
    void *handler;
#endif
    gg_query_out info;
    D3D12DDI_HRTTABLE table[2]; // direct, bundle
};
struct Q;
struct D {
    TRITON12_DEVICE_CORE triton;
    A *a;
    D3D12DDI_HRTDEVICE rt;
    const Core *c;
    const D3DDDI_DEVICECALLBACKS *k;
    Q *q[GARNET_UMD_MAX_QUEUES - 1]; // the engine keeps one
    bool lost;
    HMODULE engine, icd;
    HANDLE internal;
    D3DDDI_DEVICECALLBACKS callbacks;
    garnet_umd_runtime runtime;
    garnet_umd_queues queues;
    BC250_VKD3D_ENGINE_FUNCS api;
    BC250_VKD3D_SHELL_SERVICES services;
    PFN_vkGetInstanceProcAddr gipa;
    PFN_vkAllocateMemory alloc;
    PFN_vkFreeMemory freeVk;
    VkDevice vk;
    ID3D12Device *dev;
    decltype(&D3D12SerializeVersionedRootSignature) serialize;
    void error(HRESULT hr = DXGI_ERROR_DEVICE_REMOVED) {
        trace("device error %08lx", hr);
        c->pfnSetErrorCb(rt, hr);
    }
    void cleanup(HRESULT hr) {
        if (FAILED(hr))
            error(hr);
    }
};
// Triton reads its core at the start of each object; the rest is ours.
struct H {
    TRITON12_HEAP_CORE core;
    D *d;
    KHandle id;
    UINT64 bytes;
    VkDeviceMemory memory;
    HANDLE resource;
    D3D12_HEAP_TYPE type;
    UINT maps;
    bool borrowed; // a failed open: the runtime closes the allocation itself
};
// The DDI does not say what will be shared: every kernel resource carries how it was made, and whoever opens it, here or
// in another process, repeats the same steps on the same memory. Same driver, same layout.
struct Share {
    UINT32 magic, bytes;
    D3D12DDIARG_CREATEHEAP_0001 heap;
    bool hasResource;
    Desc resource;
};
#define SHARE_MAGIC 0x32315347u /* "GS12" */
struct B {
    TRITON12_RESOURCE_CORE core;
    H *heap;
    UINT64 offset;
    bool presentable;
    UINT64 linearBytes; // 0: tiled, no CPU access
};
struct Q {
    D *d;
    D3D12DDI_HRTCOMMANDQUEUE rt;
    HANDLE context;
    ID3D12CommandQueue *queue;
};
struct F {
    D *d;
    D3D12DDI_FENCE placement;
};
static_assert(!offsetof(D, triton) && !offsetof(H, core) && !offsetof(B, core));
template <class T, class U> static T *get(U h) { return static_cast<T *>(h.pDrvPrivate); }
#include "backend.h"
static SIZE_T calc(Adapter, const D3D12DDIARG_CALCPRIVATEDEVICESIZE *a) {
    return a && a->Interface == D3D12DDI_INTERFACE_VERSION_R8 ? sizeof(D) : 0;
}
static HRESULT create(Adapter h, const D3D12DDIARG_CREATEDEVICE_0003 *a) {
    if (!a || !a->hDrvDevice.pDrvPrivate || a->Interface != D3D12DDI_INTERFACE_VERSION_R8)
        return E_INVALIDARG;
    auto c = a->p12UMCallbacks_0022;
    auto k = a->pKTCallbacks;
    if (!c || !k)
        return E_INVALIDARG;
    // Which callbacks this Windows offers, one digit per table slot.
    auto present = [](const char *name, const void *table, size_t n) {
        char bits[129]{};
        for (size_t i = 0; i < n && i < 128; ++i)
            bits[i] = ((void *const *)table)[i] ? '1' : '0';
        trace("%s %s", name, bits);
    };
    present("core", c, sizeof *c / sizeof(void *));
    present("KT", k, sizeof *k / sizeof(void *));
#define NEED(x)                                                                                              \
    if (!(x)) {                                                                                              \
        trace("missing " #x);                                                                                \
        return DXGI_ERROR_UNSUPPORTED;                                                                       \
    }
    NEED(c->pfnCreateContextVirtualCb);
    NEED(c->pfnDestroyContextCb);
    NEED(c->pfnSetErrorCb);
    NEED(c->pfnSetCommandListErrorCb);
    NEED(c->pfnSetCommandListDDITableCb);
    NEED(c->pfnAllocateCb);
    NEED(c->pfnDeallocateCb);
    NEED(c->pfnMakeResidentCb);
    NEED(c->pfnEvictCb);
    // Windows 26200 leaves the core paging queue callbacks empty (OBSERVED).
    NEED(k->pfnCreatePagingQueueCb);
    NEED(k->pfnDestroyPagingQueueCb);
    NEED(k->pfnMakeResidentCb);
    NEED(k->pfnLock2Cb);
    NEED(k->pfnUnlock2Cb);
    NEED(k->pfnSubmitCommandCb);
    NEED(k->pfnMapGpuVirtualAddressCb);
    NEED(k->pfnFreeGpuVirtualAddressCb);
    NEED(k->pfnCreateSynchronizationObject2Cb);
    NEED(k->pfnDestroySynchronizationObjectCb);
    NEED(k->pfnSignalSynchronizationObjectFromGpuCb);
    NEED(k->pfnCreateContextVirtualCb);
    NEED(k->pfnDestroyContextCb);
    NEED(k->pfnEvictCb);
    NEED(k->pfnWaitForSynchronizationObjectFromCpuCb);
    NEED(k->pfnWaitForSynchronizationObjectFromGpuCb);
#undef NEED
    auto d = get<D>(a->hDrvDevice);
    *d = {};
    d->a = get<A>(h);
    d->rt = a->hRTDevice;
    d->c = c;
    d->k = k;
    d->triton.pUMCallbacks50 = a->p12UMCallbacks_0050;
    d->triton.phRTTableCmdList = d->a->table;
    auto hr = boot(d);
    if (FAILED(hr))
        shutdown(d);
    return hr;
}
static void destroy(Device h) {
    auto d = get<D>(h);
    for (auto q : d->q)
        if (q)
            d->error();
    shutdown(d);
    *d = {};
    trace("DestroyDevice");
}
static void release(H *b) {
    D *d = b->d;
    if (!d)
        return;
    releaseCOM(b->core.pHeap);
    if (b->memory) {
        // Drain all queues; Turnip keeps uncertain mappings for kernel teardown.
        d->runtime.detach(d->runtime.state, b->id);
        if (d->runtime.lost(d->runtime.state))
            d->lost = true;
        d->freeVk(d->vk, b->memory, nullptr);
    }
    if (d->lost)
        return;
    if (b->id && !b->borrowed) {
        D3D12DDICB_DEALLOCATE_0022 a{b->resource, b->resource ? 0u : 1u, b->resource ? nullptr : &b->id};
        d->cleanup(d->c->pfnDeallocateCb(d->rt, &a));
    }
    *b = {};
}
static constexpr UINT64 align64k(UINT64 n) { return (n + 65535) & ~65535ull; }
static HRESULT allocate(D *d, H *b, UINT64 size, HANDLE resource, D3D12DDI_CPU_PAGE_PROPERTY cpu,
                        D3D12_HEAP_FLAGS only, gw_surface *surface, const Share *share, KHandle opened) {
    auto &info = d->a->info;
    *b = {};
    b->d = d;
    b->bytes = align64k(size);
    if (!size || b->bytes > info.va_size || d->lost)
        return E_INVALIDARG;
    gw_alloc priv{GW_MAGIC, 0, b->bytes};
    D3D12DDI_ALLOCATION_INFO_0022 data{};
    data.pPrivateDriverData = surface ? (void *)surface : &priv;
    data.PrivateDriverDataSize = surface ? sizeof *surface : sizeof priv;
    D3D12DDICB_ALLOCATE_0022 a{};
    a.hResource = resource;
    a.NumAllocations = 1;
    a.pAllocationInfo = &data;
    if (resource) {
        a.pPrivateDriverData = share;
        a.PrivateDriverDataSize = sizeof *share;
    }
    data.hAllocation = opened;
    HRESULT hr = opened ? S_OK : d->c->pfnAllocateCb(d->rt, &a);
    trace("Allocate hr=%08lx bytes=%llu id=%x", hr, b->bytes, data.hAllocation);
    if (FAILED(hr))
        return hr;
    b->id = data.hAllocation;
    b->resource = resource;
    b->borrowed = opened;
    if (!b->id)
        return E_FAIL;
    garnet_umd_import imp{GARNET_STYPE_IMPORT, nullptr, b->id, b->bytes};
    VkMemoryAllocateFlagsInfo flags{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, &imp,
                                    VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT};
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &flags, b->bytes, 0};
    auto result = d->alloc(d->vk, &ai, nullptr, &b->memory);
    trace("vkAllocateMemory import id=%x result=%d", b->id, int(result));
    if (result != VK_SUCCESS)
        return E_FAIL;
    BC250_VKD3D_IMPORTED_MEMORY memory{sizeof memory, b->memory, b->bytes, 0,
                                       BC250_VKD3D_IMPORTED_MEMORY_FLAG_DEVICE_ADDRESS};
    // The runtime checked the rules of upload and readback heaps; custom ones also take textures.
    const bool mapped = cpu != D3D12DDI_CPU_PAGE_PROPERTY_NOT_AVAILABLE;
    b->type = mapped ? D3D12_HEAP_TYPE_CUSTOM : D3D12_HEAP_TYPE_DEFAULT;
    D3D12_HEAP_DESC desc{};
    desc.SizeInBytes = b->bytes;
    desc.Properties.Type = b->type;
    if (mapped) {
        desc.Properties.CPUPageProperty = cpu == D3D12DDI_CPU_PAGE_PROPERTY_WRITE_BACK
                                              ? D3D12_CPU_PAGE_PROPERTY_WRITE_BACK
                                              : D3D12_CPU_PAGE_PROPERTY_WRITE_COMBINE;
        desc.Properties.MemoryPoolPreference = D3D12_MEMORY_POOL_L0;
        only = D3D12_HEAP_FLAG_NONE;
    }
    desc.Properties.CreationNodeMask = desc.Properties.VisibleNodeMask = 1;
    desc.Alignment = 65536;
    // Everything in one heap where the engine allows it (tier 2), else the one kind asked for.
    desc.Flags = D3D12_HEAP_FLAG_NONE;
    hr = d->api.CreateHeapFromMemory(d->dev, &memory, &desc, IID_OUT(ID3D12Heap, b->core.pHeap));
    if (FAILED(hr)) {
        desc.Flags = only;
        hr = d->api.CreateHeapFromMemory(d->dev, &memory, &desc, IID_OUT(ID3D12Heap, b->core.pHeap));
    }
    trace("heap type=%u flags=%x hr=%08lx", unsigned(b->type), unsigned(desc.Flags), hr);
    b->core.Desc = desc;
    return hr;
}
static void drop(Q *q) {
    D *d = q->d;
    releaseCOM(q->queue);
    if (q->context && !d->lost) {
        D3DDDICB_DESTROYCONTEXT c{q->context};
        d->cleanup(d->c->pfnDestroyContextCb(q->rt, &c));
    }
    for (auto &x : d->q)
        if (x == q)
            x = nullptr;
    *q = {};
}
static HRESULT start(Q *q) {
    auto d = q->d;
    D3DDDICB_CREATECONTEXTVIRTUAL c{};
    c.EngineAffinity = 1;
    HRESULT hr = d->c->pfnCreateContextVirtualCb(q->rt, &c);
    trace("core context=%p hr=%08lx", c.hContext, hr);
    if (FAILED(hr))
        return hr;
    if (!(q->context = c.hContext) || c.hContext == d->internal)
        return E_FAIL;
    BC250_VKD3D_COMMAND_QUEUE_DESC desc{sizeof desc, D3D12_COMMAND_LIST_TYPE_DIRECT};
    hr = d->api.CreateCommandQueue(d->dev, &desc, q, IID_OUT(ID3D12CommandQueue, q->queue));
    return hr;
}
static HRESULT CreateCommandQueue(Device dev, const D3D12DDIARG_CREATECOMMANDQUEUE_0050 *a, Queue h,
                                  D3D12DDI_HRTCOMMANDQUEUE rt) {
    auto d = get<D>(dev);
    auto q = get<Q>(h);
    size_t slot = 0;
    while (slot < ARRAYSIZE(d->q) && InterlockedCompareExchangePointer((void **)&d->q[slot], q, nullptr))
        ++slot;
    if (slot == ARRAYSIZE(d->q))
        return E_OUTOFMEMORY;
    if (d->lost || !rt.handle || !a || a->NodeMask > 1 || (unsigned(a->QueueFlags) & ~7u) ||
        a->SchedulingGroup.pDrvPrivate) {
        d->q[slot] = nullptr;
        return E_NOTIMPL;
    }
    trace("queue %zu flags=%x", slot, unsigned(a->QueueFlags));
    *q = {d, rt};
    HRESULT hr = start(q);
    trace("CreateCommandQueue hr=%08lx", hr);
    if (FAILED(hr))
        drop(q);
    return hr;
}
static void DestroyCommandQueue(Device, Queue h) {
    trace("DestroyCommandQueue");
    drop(get<Q>(h));
}
static HRESULT MapHeap(Device dev, Heap h, void **out) {
    auto b = get<H>(h);
    if (!b || !out || b->d != get<D>(dev) || b->d->lost)
        return E_INVALIDARG;
    HRESULT hr = b->d->api.MapHeap(b->core.pHeap, out);
    if (SUCCEEDED(hr))
        ++b->maps;
    return hr;
}
static void UnmapHeap(Device dev, Heap h) {
    auto b = get<H>(h);
    if (!b || !b->maps)
        return get<D>(dev)->error(E_INVALIDARG);
    --b->maps;
    b->d->cleanup(b->d->api.UnmapHeap(b->core.pHeap));
}
static D3D12DDI_HEAP_AND_RESOURCE_SIZES resourceSizes(Device, const D3D12DDIARG_CREATEHEAP_0001 *a,
                                                      const D3D12DDIARG_CREATERESOURCE_0075 *r,
                                                      D3D12DDI_HPROTECTEDRESOURCESESSION_0030) {
    return {a ? sizeof(H) : 0, r ? sizeof(B) : 0};
}
static_assert(sizeof(D3D12DDI_CLEAR_VALUES) == sizeof(D3D12_CLEAR_VALUE) &&
              offsetof(D3D12DDI_CLEAR_VALUES, Color) == offsetof(D3D12_CLEAR_VALUE, Color));
struct Linear {
    D3D12_RESOURCE_DESC1 desc{};
    BC250_VKD3D_LINEAR_IMAGE_INFO info{sizeof info};
    BC250_VKD3D_LINEAR_IMAGE_CREATE facts{sizeof facts};
    BC250_VKD3D_SUBRESOURCE_LAYOUT layouts[256];
    UINT count = 0;
};
// The linear image of a texture the CPU may reach. False: it has none, and the texture stays opaque.
// shortcut: 256 subresources, raise it when a program maps a larger texture.
static bool linearOf(D *d, const Desc *r, Linear &l) {
    const bool volume = r->ResourceType == D3D12DDI_RT_TEXTURE3D;
    const UINT count = r->MipLevels * (volume ? 1u : r->DepthOrArraySize);
    if (r->ResourceType == D3D12DDI_RT_BUFFER || r->SampleDesc.Count != 1 || !count || count > ARRAYSIZE(l.layouts) ||
        (r->Flags & D3D12DDI_RESOURCE_FLAG_0003_DEPTH_STENCIL) || r->Layout > D3D12DDI_TL_ROW_MAJOR)
        return false;
    D3D12_RESOURCE_DESC desc;
    t12ResourceDesc(r, &desc);
    desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN; // the call selects linear tiling, not the layout
    desc.Flags &= ~D3D12_RESOURCE_FLAG_ALLOW_CROSS_ADAPTER; // the engine knows neither
    static_assert(offsetof(D3D12_RESOURCE_DESC1, SamplerFeedbackMipRegion) ==
                  offsetof(D3D12_RESOURCE_DESC, Flags) + sizeof desc.Flags);
    memcpy(&l.desc, &desc, offsetof(D3D12_RESOURCE_DESC1, SamplerFeedbackMipRegion));
    l.count = count;
    return SUCCEEDED(d->api.QueryLinearImageLayouts(d->dev, &l.desc, &l.info, &l.facts, count, l.layouts)) &&
           l.info.MemorySize && l.info.MemorySize <= GW_VA_END / 2 && !l.info.Offset && l.info.MemoryAlignment &&
           !(65536 % l.info.MemoryAlignment) && (l.info.MemoryTypeBits & 1);
}
// Asked before the heap is known. Without a readable layout the runtime refuses the CPU, so every texture that can be
// linear is announced so; it is only made so on a CPU-visible heap. The size holds either.
static void allocationInfo(Device dev, const D3D12DDIARG_CREATERESOURCE_0075 *r75,
                           D3D12DDI_RESOURCE_OPTIMIZATION_FLAGS flags, UINT align, UINT nodes,
                           D3D12DDI_RESOURCE_ALLOCATION_INFO_0022 *out) {
    t12CheckResourceAllocationInfo0075(dev, r75, flags, align, nodes, out);
    auto r = (const Desc *)r75;
    Linear l;
    if (!out || !r || !linearOf(get<D>(dev), r, l))
        return;
    out->Layout = D3D12DDI_TL_ROW_MAJOR;
    const UINT64 unit = out->ResourceDataAlignment ? out->ResourceDataAlignment : 65536;
    const UINT64 need = (l.info.MemorySize + unit - 1) / unit * unit;
    // For a layout the program chose the engine has no answer, and Windows removes the device over a wrong size.
    if (r->Layout == D3D12DDI_TL_ROW_MAJOR || out->ResourceDataSize < need)
        out->ResourceDataSize = need;
}
// A heap comes with a resource (a committed one, or the buffer that covers an API heap) or alone. A resource
// without one is placed in the heap of the covering buffer it names.
static HRESULT place(D *d, const D3D12DDIARG_CREATEHEAP_0001 *a, H *b, HANDLE rt, const Desc *r,
                     const D3D12DDI_CLEAR_VALUES *clear, B *x, KHandle opened = 0) {
    D3D12_RESOURCE_DESC desc{};
    const bool buffer = r && r->ResourceType == D3D12DDI_RT_BUFFER;
    UINT64 off = 0, size = a ? a->ByteSize : 0;
    auto cover = r && !a ? get<B>(r->ReuseBufferGPUVA.BaseAddress.UMD.hResource) : nullptr;
    const bool cpu = a ? a->CPUPageProperty != D3D12DDI_CPU_PAGE_PROPERTY_NOT_AVAILABLE
                       : cover && cover->heap && cover->heap->type == D3D12_HEAP_TYPE_CUSTOM;
    Linear cpuLinear;
    const bool mapped = r && (cpu || (r->Flags & D3D12DDI_RESOURCE_FLAG_0003_CROSS_ADAPTER)) && linearOf(d, r, cpuLinear);
    auto only = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    if (r) {
        t12ResourceDesc(r, &desc);
        if (!buffer && desc.Layout == D3D12_TEXTURE_LAYOUT_ROW_MAJOR)
            desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN; // our own announcement (allocationInfo)
        if (mapped)
            size = cpuLinear.info.MemorySize;
        else if (!buffer) {
            D3D12_RESOURCE_ALLOCATION_INFO i{};
            COM(d->dev, GetResourceAllocationInfo, &i, 0, 1, &desc);
            size = i.SizeInBytes;
            only = desc.Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)
                       ? D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES
                       : D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES;
        } else
            size = r->Width; // ByteSize may be UINT64_MAX; the covering buffer defines the extent
    } else if (a) {
        D3D12_HEAP_FLAGS f;
        convert_D3D12DDI_HEAP_FLAGS_D3D12_HEAP_FLAGS(&a->Flags, &f);
        only = D3D12_HEAP_FLAGS(f & ~D3D12_HEAP_FLAG_ALLOW_DISPLAY);
    }
    if (!size || size > GW_VA_END / 2)
        return E_INVALIDARG;
    D3D12_RESOURCE_DESC1 linear{};
    BC250_VKD3D_LINEAR_IMAGE_INFO layout{sizeof layout};
    gw_surface surface{};
    // DXGI gives no present bit: simple committed BGRA and RGBA render targets must also work as back buffers. Direct3D 11
    // opens only linear surfaces: simultaneous access is what a program asks for when it shares a texture.
    const bool shows = desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM || desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM;
    const bool simultaneous = desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;
    bool display = a && r && rt && !mapped && a->CPUPageProperty == D3D12DDI_CPU_PAGE_PROPERTY_NOT_AVAILABLE &&
                   !(a->Flags & D3D12DDI_HEAP_FLAG_PRIMARY) && desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D &&
                   ((shows && desc.Flags == D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) || simultaneous) &&
                   !(desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL) &&
                   desc.DepthOrArraySize == 1 && desc.MipLevels == 1 && desc.SampleDesc.Count == 1 &&
                   desc.Width <= GS_MAX_DIM && gs_describe(&surface, UINT(desc.Width), desc.Height, desc.Format, 0);
    if (display) {
        memcpy(&linear, &desc, offsetof(D3D12_RESOURCE_DESC1, SamplerFeedbackMipRegion));
        HRESULT hr = d->api.QueryLinearImage(d->dev, &linear, &layout);
        trace("linear query hr=%08lx pitch=%llu offset=%llu bytes=%llu align=%llu", hr, layout.RowPitch,
              layout.Offset, layout.MemorySize, layout.MemoryAlignment);
        const bool fits = SUCCEEDED(hr) && layout.MemorySize && layout.MemorySize <= GW_VA_END / 2 &&
                          (layout.MemoryTypeBits & 1) && !layout.Offset && layout.MemoryAlignment &&
                          !(65536 % layout.MemoryAlignment) && surface.pitch == layout.RowPitch;
        if (fits)
            size = surface.bytes = align64k(surface.bytes > layout.MemorySize ? surface.bytes : layout.MemorySize);
        else if (simultaneous)
            display = false; // tiled: shared between Direct3D 12 devices only
        else
            return E_NOTIMPL;
    }
    if (a) {
        if (!b || a->CreationNodeMask > 1 || a->VisibleNodeMask > 1)
            return E_INVALIDARG;
        Share share{SHARE_MAGIC, sizeof share, *a, r != nullptr};
        if (r)
            share.resource = *r;
        HRESULT hr = allocate(d, b, size, rt, a->CPUPageProperty, only, display ? &surface : nullptr, &share, opened);
        if (FAILED(hr) || !r)
            return hr;
    } else {
        auto &base = r->ReuseBufferGPUVA.BaseAddress.UMD;
        if (!cover) // reserved: tiled resources are not offered
            return E_NOTIMPL;
        b = cover->heap;
        off = base.Offset;
        if (!b || b->d != d || cover->offset || off > b->bytes || size > b->bytes - off)
            return E_INVALIDARG;
    }
    x->core.Desc = *r;
    if (!buffer && r->Layout == D3D12DDI_TL_ROW_MAJOR)
        x->core.Desc.Layout = D3D12DDI_TL_UNDEFINED;
    x->core.hRTResource = {rt};
    x->heap = b;
    x->offset = off;
    auto state = (D3D12_RESOURCE_STATES)r->InitialResourceState;
    if (mapped) {
        Linear bound = cpuLinear;
        HRESULT hr = d->api.CreateLinearPlacedResource2(d->dev, b->core.pHeap, off, &cpuLinear.desc, state,
            (const D3D12_CLEAR_VALUE *)clear, IID_OUT(ID3D12Resource, x->core.pResource), &bound.info, &bound.facts,
            bound.count, bound.layouts);
        trace("CPU texture hr=%08lx pitch=%llu bytes=%llu id=%x+%llu", hr, bound.info.RowPitch, bound.info.MemorySize,
              b->id, off);
        if (FAILED(hr))
            return hr;
        x->linearBytes = size;
        return S_OK;
    }
    if (display) {
        BC250_VKD3D_LINEAR_IMAGE_INFO bound{sizeof bound};
        HRESULT hr = d->api.CreateLinearPlacedResource(d->dev, b->core.pHeap, off, &linear, state,
            (const D3D12_CLEAR_VALUE *)clear, IID_OUT(ID3D12Resource, x->core.pResource), &bound);
        trace("linear bind hr=%08lx pitch=%llu id=%x", hr, bound.RowPitch, b->id);
        if (FAILED(hr))
            return hr;
        if (memcmp(&layout, &bound, sizeof layout)) {
            releaseCOM(x->core.pResource);
            return E_FAIL;
        }
        x->presentable = shows;
        return S_OK;
    }
    if (buffer)
        state = D3D12_RESOURCE_STATE_COMMON;
    HRESULT hr = COM(d->dev, CreatePlacedResource, b->core.pHeap, off, &desc, state,
                     buffer ? nullptr : (const D3D12_CLEAR_VALUE *)clear, IID_OUT(ID3D12Resource, x->core.pResource));
    if (FAILED(hr))
        return hr;
    if (buffer) {
        x->core.GpuVa = COM(x->core.pResource, GetGPUVirtualAddress);
        x->core.pPlaceHeap = b->core.pHeap;
        x->core.PlaceProps = b->core.Desc.Properties;
    }
    return S_OK;
}
static HRESULT CreateHeapAndResource(Device dev, const D3D12DDIARG_CREATEHEAP_0001 *a, Heap h,
                                     D3D12DDI_HRTRESOURCE rt, const D3D12DDIARG_CREATERESOURCE_0075 *r75,
                                     const D3D12DDI_CLEAR_VALUES *clear,
                                     D3D12DDI_HPROTECTEDRESOURCESESSION_0030 protect, Resource res) {
    auto d = get<D>(dev);
    auto b = get<H>(h);
    auto x = get<B>(res);
    auto r = (const Desc *)r75; // 0075 only appends (tritonDdiGen12_translate.c asserts it)
    if (a)
        trace(" heap bytes=%llx align=%llx cpu=%u flags=%x", a->ByteSize, a->Alignment,
              unsigned(a->CPUPageProperty), unsigned(a->Flags));
    if (r)
        trace(" res type=%u %llux%ux%u mips=%u format=%u samples=%u layout=%u flags=%x state=%x base=%p+%llu",
              unsigned(r->ResourceType), r->Width, r->Height, r->DepthOrArraySize, r->MipLevels,
              unsigned(r->Format), r->SampleDesc.Count, unsigned(r->Layout), unsigned(r->Flags),
              unsigned(r->InitialResourceState), r->ReuseBufferGPUVA.BaseAddress.UMD.hResource.pDrvPrivate,
              r->ReuseBufferGPUVA.BaseAddress.UMD.Offset);
    if (a && b)
        *b = {};
    if (x)
        *x = {};
    const bool refused = d->lost || protect.pDrvPrivate || (!a && !r) || bool(x) != bool(r) ||
                         (r && (r->pRowMajorLayout || r75->SamplerFeedbackMipRegion.Width)); // the first: cross-adapter
    HRESULT hr = refused ? E_NOTIMPL : place(d, a, a ? b : nullptr, rt.handle, r, clear, x);
    if (FAILED(hr)) {
        if (x)
            *x = {};
        if (a && b)
            release(b);
        // Any other error and the runtime removes the device (OBSERVED).
        return d->lost ? D3DDDIERR_DEVICEREMOVED : E_OUTOFMEMORY;
    }
    return hr;
}
// Another D3D12 device made it (Share), or Direct3D 11 (its gw_surface).
static HRESULT describeOpened(D *d, const D3D12DDIARG_OPENHEAP_0003 *a, Share *share) {
    if (!a || a->NumAllocations != 1 || !a->pOpenAllocationInfo || !a->pOpenAllocationInfo->hAllocation)
        return E_INVALIDARG;
    if (a->pPrivateDriverData && a->PrivateDriverDataSize == sizeof *share) {
        memcpy(share, a->pPrivateDriverData, sizeof *share); // written by any process: no pointer of it is followed
        if (share->magic == SHARE_MAGIC && share->bytes == sizeof *share) {
            share->resource.ReuseBufferGPUVA = {};
            share->resource.pRowMajorLayout = nullptr;
            return S_OK;
        }
    }
    gw_surface s;
    auto o = a->pOpenAllocationInfo;
    if (!gs_valid(o->pPrivateDriverData, o->PrivateDriverDataSize, &s))
        return E_INVALIDARG;
    *share = {SHARE_MAGIC, sizeof *share, {}, true};
    share->heap.ByteSize = s.bytes;
    auto &r = share->resource;
    r.ResourceType = D3D12DDI_RT_TEXTURE2D;
    r.Width = s.width;
    r.Height = s.height;
    r.DepthOrArraySize = r.MipLevels = 1;
    r.Format = DXGI_FORMAT(s.format);
    r.SampleDesc.Count = 1;
    // The surface does not say how it was bound: every use its format allows.
    const auto base = D3D12DDI_RESOURCE_FLAG_0003_SHADER_RESOURCE | D3D12DDI_RESOURCE_FLAG_0003_SIMULTANEOUS_ACCESS;
    const auto rt = D3D12DDI_RESOURCE_FLAG_0003_RENDER_TARGET, ua = D3D12DDI_RESOURCE_FLAG_0022_UNORDERED_ACCESS;
    for (auto more : {rt | ua, rt, ua, D3D12DDI_RESOURCE_FLAG_0003_NONE}) {
        r.Flags = base | more;
        D3D12_RESOURCE_DESC desc;
        D3D12_RESOURCE_DESC1 linear{};
        BC250_VKD3D_LINEAR_IMAGE_INFO layout{sizeof layout};
        t12ResourceDesc(&r, &desc);
        memcpy(&linear, &desc, offsetof(D3D12_RESOURCE_DESC1, SamplerFeedbackMipRegion));
        if (SUCCEEDED(d->api.QueryLinearImage(d->dev, &linear, &layout)))
            return layout.RowPitch == s.pitch && layout.MemorySize <= s.bytes ? S_OK : E_NOTIMPL;
    }
    return E_NOTIMPL;
}
static D3D12DDI_HEAP_AND_RESOURCE_SIZES openedSizes(Device, const D3D12DDIARG_OPENHEAP_0003 *,
                                                    D3D12DDI_HPROTECTEDRESOURCESESSION_0030) {
    return {sizeof(H), sizeof(B)};
}
static HRESULT OpenHeapAndResource(Device dev, const D3D12DDIARG_OPENHEAP_0003 *a, Heap h, D3D12DDI_HRTRESOURCE rt,
                                   D3D12DDI_HPROTECTEDRESOURCESESSION_0030 protect, Resource res) {
    auto d = get<D>(dev);
    auto b = get<H>(h);
    auto x = get<B>(res);
    if (a)
        trace(" open allocations=%u id=%x private=%u/%u state=%x rt=%p", a->NumAllocations,
              a->pOpenAllocationInfo ? a->pOpenAllocationInfo->hAllocation : 0, a->PrivateDriverDataSize,
              a->pOpenAllocationInfo ? a->pOpenAllocationInfo->PrivateDriverDataSize : 0,
              unsigned(a->InitialResourceState), rt.handle);
    if (b)
        *b = {};
    if (x)
        *x = {};
    Share share;
    HRESULT hr = d->lost || !b || protect.pDrvPrivate ? E_INVALIDARG : describeOpened(d, a, &share);
    if (SUCCEEDED(hr) && share.hasResource && !x)
        hr = E_INVALIDARG;
    if (SUCCEEDED(hr)) {
        auto r = share.hasResource ? &share.resource : nullptr;
        if (r) {
            trace(" of type=%u %llux%ux%u mips=%u format=%u flags=%x", unsigned(r->ResourceType), r->Width, r->Height,
                  r->DepthOrArraySize, r->MipLevels, unsigned(r->Format), unsigned(r->Flags));
            r->InitialResourceState = a->InitialResourceState;
        }
        hr = place(d, &share.heap, b, rt.handle, r, nullptr, x, a->pOpenAllocationInfo->hAllocation);
        trace(" opened hr=%08lx", hr);
    }
    if (FAILED(hr)) {
        if (x) {
            releaseCOM(x->core.pResource);
            *x = {};
        }
        if (b)
            release(b);
        return d->lost ? D3DDDIERR_DEVICEREMOVED : E_OUTOFMEMORY;
    }
    b->borrowed = false; // from here the runtime expects us to close it
    return hr;
}
static void DestroyHeapAndResource(Device dev, Heap h, Resource r) {
    if (auto x = get<B>(r)) {
        t12ShadowResourceGone(&get<D>(dev)->triton, &x->core);
        releaseCOM(x->core.pResource);
        *x = {};
    }
    if (auto b = get<H>(h))
        release(b);
}
static KHandle CheckResourceAllocationHandle(Device, Resource r) {
    auto x = get<B>(r);
    return x && x->heap ? x->heap->id : 0;
}
static void existingInfo(Device dev, Resource r, D3D12DDI_RESOURCE_ALLOCATION_INFO_0022 *out) {
    t12CheckExistingResourceAllocationInfo(dev, r, out);
    auto x = get<B>(r);
    if (out && x && x->linearBytes) {
        out->Layout = D3D12DDI_TL_ROW_MAJOR;
        out->ResourceDataSize = x->linearBytes;
    }
}
static void subresourceInfo(Device dev, Resource r, UINT sub, D3D12DDI_SUBRESOURCE_INFO *out) {
    auto x = get<B>(r);
    Linear l;
    if (!out || !x || !x->linearBytes || !linearOf(get<D>(dev), &x->core.Desc, l) || sub >= l.count)
        return t12CheckSubresourceInfo(dev, r, sub, out);
    auto &s = l.layouts[sub];
    *out = {};
    out->Offset = s.Offset;
    out->RowStride = s.RowPitch;
    out->DepthStride = x->core.Desc.ResourceType == D3D12DDI_RT_TEXTURE3D ? s.DepthPitch : s.Size;
    if (callTrace)
        trace("CPU texture sub=%u offset=%llu stride=%llu depth=%llu", sub, out->Offset, out->RowStride, out->DepthStride);
}
// Windowed flip only. The runtime submits the present on the queue's WDDM context.
static void Present(List list, Queue queue, const D3D12DDIARG_PRESENT_0001 *a, D3D12DDI_PRESENT_0051 *out,
                    D3D12DDI_PRESENT_CONTEXTS_0051 *contexts, D3D12DDI_PRESENT_HWQUEUES_0051 *hw) {
    if (out) *out = {};
    if (contexts) *contexts = {};
    if (hw) *hw = {};
    auto q = get<Q>(queue);
    auto d = owner(queue);
    auto s = a && a->SurfacesToPresent == 1 ? a->phSurfacesToPresent : nullptr;
    auto x = s ? get<B>(s->hSurface) : nullptr;
    if (!d || d->lost || !q->context || !out || !contexts || !x || !x->presentable ||
        !x->heap || x->heap->d != d || !x->heap->id || x->offset || s->SubResourceIndex ||
        a->hDstResource.pDrvPrivate || (list.pDrvPrivate && owner(list) != d)) {
        trace("Present refused count=%u dst=%p contexts=%p", a ? a->SurfacesToPresent : 0,
              a ? a->hDstResource.pDrvPrivate : nullptr, contexts);
        if (d) d->error(E_NOTIMPL);
        return;
    }
    out->BroadcastSrcAllocation[0] = x->heap->id;
    out->BackBufferMultiplicity = 1;
    contexts->hContext = q->context;
    trace("Present id=%x context=%p", x->heap->id, q->context);
}
// Only heaps go to the kernel: Turnip keeps its private allocations (pipelines, descriptors) resident.
static bool heaps(D *d, UINT n, const D3D12DDI_HANDLE_AND_TYPE *objects, KHandle *&ids, UINT &count) {
    count = 0;
    ids = objects && n ? (KHandle *)malloc(n * sizeof *ids) : nullptr;
    if (!ids)
        return false;
    for (UINT i = 0; i < n; ++i) {
        if (objects[i].Type != D3D12DDI_HT_HEAP) {
            trace("resident object type=%u skipped", unsigned(objects[i].Type));
            continue;
        }
        auto b = (H *)objects[i].Handle;
        if (!b || b->d != d)
            return false;
        ids[count++] = b->id;
    }
    return true;
}
static HRESULT MakeResident(Device dev, D3D12DDIARG_MAKERESIDENT_0001 *a) {
    if (!a)
        return E_INVALIDARG;
    a->WaitMask = 0;
    if (!a->NumObjects)
        return S_OK;
    D *d = get<D>(dev);
    KHandle *ids;
    UINT count;
    HRESULT hr = E_INVALIDARG;
    if (heaps(d, a->NumObjects, a->pObjects, ids, count) && a->NumAdapters == 1 && a->pRTPagingQueue &&
        a->pPagingFenceValue) {
        hr = S_OK;
        if (count) {
            D3DDDI_MAKERESIDENT r{};
            r.NumAllocations = count;
            r.AllocationList = ids;
            r.Flags = a->Flags;
            hr = d->c->pfnMakeResidentCb(d->rt, *a->pRTPagingQueue, &r);
            if (hr == E_PENDING) {
                *a->pPagingFenceValue = r.PagingFenceValue;
                a->WaitMask = 1;
            }
        }
    }
    free(ids);
    return hr;
}
static HRESULT Evict(Device dev, const D3D12DDIARG_EVICT *a) {
    D *d = get<D>(dev);
    KHandle *ids = nullptr;
    UINT count;
    HRESULT hr = E_INVALIDARG;
    if (a && heaps(d, a->NumObjects, a->pObjects, ids, count)) {
        hr = S_OK;
        if (count) {
            D3DDDICB_EVICT e{};
            e.NumAllocations = count;
            e.AllocationList = ids;
            e.Flags = a->Flags;
            hr = d->c->pfnEvictCb(d->rt, &e);
        }
    }
    free(ids);
    return hr;
}
// Asked for every object while the runtime is traced (OBSERVED). Nothing is reported.
static void GetDebugAllocationInfo(Device, D3D12DDI_HANDLE_AND_TYPE, UINT *ranges,
                                   D3D12DDI_DEBUG_VIRTUAL_ADDRESS_ALLOCATION_INFO_0012 *, UINT *handles,
                                   D3D12DDI_DEBUG_KMT_ALLOCATION_INFO_0014 *) {
    *ranges = *handles = 0;
}
static HRESULT CreateFence(Device d, Fence h, const D3D12DDIARG_CREATE_FENCE *a) {
    if (!a || a->FenceCount != 1 || !a->Fences)
        return E_INVALIDARG;
    *get<F>(h) = {get<D>(d), *a->Fences};
    return S_OK;
}
static void DestroyFence(Device, Fence h) { *get<F>(h) = {}; }
// Software scheduling: runtime broadcasts its own packet on the registered context.
static void operation(Queue h, D3D12DDIARG_FENCE_OPERATION *a) {
    auto q = get<Q>(h);
    auto f = a ? get<F>(a->Fence) : nullptr;
    if (!f || f->d != q->d || q->d->lost)
        return q->d->error();
    a->PhysicalAdapterMask = 1;
}
// Submits and returns: the runtime orders its own fence packets on the same context, and the program keeps what
// the GPU still uses. Waiting here would deadlock a program that has queued a wait it signals later.
static HRESULT execute(Q *q, UINT n, ID3D12CommandList **items) {
    COM(q->queue, ExecuteCommandLists, n, items);
    HRESULT hr = COM(q->d->dev, GetDeviceRemovedReason);
    if (FAILED(hr))
        trace("Execute lists=%u hr=%08lx", n, hr);
    return hr;
}
static void ExecuteCommandLists(Queue h, UINT n, const List *lists) {
    auto q = get<Q>(h);
    auto d = q->d;
    if (d->lost || !n || !lists)
        return d->error(d->lost ? DXGI_ERROR_DEVICE_REMOVED : E_INVALIDARG);
    auto items = (ID3D12CommandList **)malloc(n * sizeof(void *));
    HRESULT hr = items ? S_OK : E_OUTOFMEMORY;
    for (UINT i = 0; i < n && SUCCEEDED(hr); ++i) {
        auto l = get<TRITON12_LIST>(lists[i]);
        if (l && l->pDev == &d->triton && l->pList && !l->AwaitingReset)
            items[i] = (ID3D12CommandList *)l->pList;
        else
            hr = E_INVALIDARG;
    }
    if (SUCCEEDED(hr))
        hr = execute(q, n, items);
    free(items);
    if (FAILED(hr)) {
        d->lost = true;
        d->error(hr);
    }
}
#include "format-ddi.h"
