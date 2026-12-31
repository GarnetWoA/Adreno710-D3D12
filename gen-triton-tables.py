"""Wrap every slot in the exact Triton table layouts."""
import re
from pathlib import Path

header = Path("d3d12umddi.h").read_text()
tables = [
    ("D3D12DDI_DEVICE_FUNCS_CORE_0080", 122),
    ("D3D12DDI_COMMAND_LIST_FUNCS_3D_0074", 68),
    ("D3D12DDI_COMMAND_QUEUE_FUNCS_CORE_0001", 7),
]
with Path("triton-slots.inc").open("w") as out:
    for kind, count in tables:
        body = header.split("typedef struct " + kind + "\n", 1)[1].split("}", 1)[0]
        fields = re.findall(r"\b(pfn\w+)\s*[;)]", body)
        assert len(fields) == count, (kind, len(fields), count)
        print(f"static_assert(sizeof({kind}) == {count} * sizeof(void *));", file=out)
        print(f"[[maybe_unused]] static void scopeTable({kind} &t) {{", file=out)
        for field in fields:
            if field.startswith(("pfnUnused", "pfnReserved")):
                continue
            print(f'    if (!t.{field}) t.{field} = tritonRefuse<decltype(t.{field}), "{field}">::call;', file=out)
            print(f'    t.{field} = scopedSlot<decltype(t.{field}), "{field}">::bind(t.{field});', file=out)
        print("}", file=out)
