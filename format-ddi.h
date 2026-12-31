#include "format.h"
struct FormatHost {
    ID3D12Device *dev;
    bool format(unsigned f, unsigned &a, unsigned &b) {
        D3D12_FEATURE_DATA_FORMAT_SUPPORT q{};
        q.Format = (DXGI_FORMAT)f;
        if (FAILED(dev->lpVtbl->CheckFeatureSupport(dev, D3D12_FEATURE_FORMAT_SUPPORT, &q, sizeof q))) return false;
        a = ((q.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE) ? SAMPLE : 0) |
            ((q.Support1 & D3D12_FORMAT_SUPPORT1_RENDER_TARGET) ? RT : 0) |
            ((q.Support1 & D3D12_FORMAT_SUPPORT1_BLENDABLE) ? BLEND : 0) |
            ((q.Support1 & D3D12_FORMAT_SUPPORT1_IA_VERTEX_BUFFER) ? VERTEX : 0) |
            ((q.Support1 & D3D12_FORMAT_SUPPORT1_MULTISAMPLE_LOAD) ? MSLOAD : 0);
        b = ((q.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD) ? LOAD : 0) |
            ((q.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE) ? STORE : 0) |
            ((q.Support2 & D3D12_FORMAT_SUPPORT2_OUTPUT_MERGER_LOGIC_OP) ? LOGIC : 0);
        return true;
    }
    bool quality(unsigned f, unsigned count, unsigned &n) {
        n = 0;
        if (!count || count > 16 || (count & (count - 1))) // Windows asks 1 to 32 for each format
            return true;
        D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS q{};
        q.Format = (DXGI_FORMAT)f;
        q.SampleCount = count;
        q.Flags = D3D12_MULTISAMPLE_QUALITY_LEVELS_FLAG_NONE;
        if (FAILED(dev->lpVtbl->CheckFeatureSupport(dev, D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &q, sizeof q))) return false;
        n = q.NumQualityLevels;
        return true;
    }
};
static void CheckFormatSupport(Device d, DXGI_FORMAT f, UINT *out) {
    if (!out) return;
    FormatHost h{get<D>(d)->dev};
    *out = format_support(h, (unsigned)f);
}
static void CheckMultisampleQualityLevels(Device d, DXGI_FORMAT f, UINT count,
                                          D3D12DDI_MULTISAMPLE_QUALITY_LEVEL_FLAGS flags, UINT *out) {
    if (!out) return;
    FormatHost h{get<D>(d)->dev};
    *out = msaa_quality(h, (unsigned)f, count, (unsigned)flags);
}
