// Every slot of a table: ours or Triton's, a refusal where there is none, and always inside the device's scope.
template <class T, Name name> struct tritonRefuse;
template <class Ret, class First, class... Rest, Name name>
struct tritonRefuse<Ret (*)(First, Rest...), name> {
    static Ret call(First h, Rest...) {
        trace("refused %s", name.text);
        auto d = owner(h);
        if constexpr (__is_same(First, List)) {
            auto l = get<TRITON12_LIST>(h);
            if (d && l)
                d->c->pfnSetCommandListErrorCb(l->hRTList, E_NOTIMPL);
        } else if (d) {
            d->error(E_NOTIMPL);
        }
        if constexpr (__is_same(Ret, HRESULT))
            return E_NOTIMPL;
        else if constexpr (!__is_same(Ret, void))
            return Ret{};
    }
};
template <class T, Name name> struct scopedSlot;
template <class Ret, class First, class... Rest, Name name>
struct scopedSlot<Ret (*)(First, Rest...), name> {
    using Fn = Ret (*)(First, Rest...);
    static inline Fn target;
    static Fn bind(Fn fn) { target = fn; return call; }
    static Ret call(First h, Rest... rest) {
        constexpr std::string_view n(name.text);
        constexpr bool quiet = n.ends_with("CheckFormatSupport") || n.ends_with("QualityLevels");
        if constexpr (callTrace && !quiet)
            trace("%s", name.text);
        Scope scope(owner(h));
        if constexpr (__is_same(Ret, HRESULT)) {
            HRESULT hr = target(h, rest...);
            if (FAILED(hr))
                trace("%s hr=%08lx", name.text, hr);
            // Windows takes the whole device away for any other failure of a creation (OBSERVED: refused indirect signature).
            if constexpr (n.starts_with("pfnCreate"))
                if (hr == E_NOTIMPL)
                    return E_OUTOFMEMORY;
            return hr;
        } else
            return target(h, rest...);
    }
};
#include "triton-slots.inc"
