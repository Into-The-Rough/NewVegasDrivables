# Dear ImGui source provenance

DrivablesNVSE vendors the minimal core source set from Dear ImGui v1.92.9.

- upstream release: https://github.com/ocornut/imgui/releases/tag/v1.92.9
- source archive: https://github.com/ocornut/imgui/archive/refs/tags/v1.92.9.tar.gz
- archive SHA-256: `af97ed649182c39314320514a672b82008ab462b9293fe23d37b30bfa5d05519`
- license: MIT, reproduced in `LICENSE.txt`

Included upstream files are `imconfig.h`, `imgui.h`, `imgui_internal.h`,
`imgui.cpp`, `imgui_draw.cpp`, `imgui_tables.cpp`, `imgui_widgets.cpp`, and the
three `imstb_*.h` implementation headers. Drivables supplies its own input and
Direct3D 9 renderer integration; no Dear ImGui backend or external runtime DLL
is used.
