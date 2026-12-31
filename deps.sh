inputs=$here/.deps/inputs
dx=$inputs/directx
wdk=$here/.deps/ov
includes=(-DCINTERFACE -I"$inputs/ddi" -I"$inputs/include" -I"$inputs/vulkan" -I"$inputs/headers")
