# vcpkg overlay ports for the browser build

Only the `wasm-release` preset uses these ports. The desktop presets use the ports of the vcpkg submodule, so their
binary cache stays valid.

| Port | Change | Why |
|---|---|---|
| `bgfx` | `skip-bimg-encode-on-emscripten.patch`: no `bimg_encode` library under Emscripten. | The nvtt encoder in bimg does not know the wasm32 CPU (`posh.h`), so it does not compile. The browser build does not encode textures. |

When the vcpkg submodule moves to a new commit, copy its `ports/bgfx` again and keep the patch.
