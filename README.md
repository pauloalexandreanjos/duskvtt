# DuskVTT

DuskVTT is a C++20 virtual tabletop built on DuskUI, DuskGPU, and SDL3.

## Requirements

- A C++20 compiler, CMake 3.21 or newer, Ninja, and Git.
- A bootstrapped [vcpkg](https://github.com/microsoft/vcpkg) checkout with
  `VCPKG_ROOT` set to its path.
- DuskUI in `external/duskui`, with DuskGPU in
  `external/duskui/external/duskgpu`.
- `glslc` on `PATH` to compile the lighting shaders.
- Poppler's `pdfinfo` and `pdftoppm` tools on `PATH` for PDF inspection and
  rendering (`poppler-utils` on Debian/Ubuntu).
- A working SDL3 GPU backend to run the application.

The root `vcpkg.json` pins the same baseline and graphics/media features as
DuskUI and DuskGPU, and adds ENet. GoogleTest is installed when
`BUILD_TESTING=ON`. The root `vcpkg-configuration.json` reuses DuskGPU's SDL3
overlay, including Wayland decorations on Linux. Only the top-level manifest
is installed, so these dependencies must stay in sync with the external
checkouts.

Set up the checkouts once, skipping any that already exist:

```sh
git clone https://github.com/pauloalexandreanjos/duskui.git external/duskui
git clone https://github.com/pauloalexandreanjos/duskgpu.git external/duskui/external/duskgpu
git clone https://github.com/microsoft/vcpkg.git "$HOME/vcpkg"
"$HOME/vcpkg/bootstrap-vcpkg.sh" -disableMetrics
export VCPKG_ROOT="$HOME/vcpkg"
```

On Windows, bootstrap with `bootstrap-vcpkg.bat`, set `VCPKG_ROOT`, and run
CMake in a shell with the C++ compiler available. Linux also needs native
build tools and window/audio development headers; see DuskGPU's
[native prerequisites](https://github.com/pauloalexandreanjos/duskgpu#requirements).
For Wayland decorations, install libdecor development files and a runtime
plugin (`libdecor-0-dev libdecor-0-plugin-1-cairo` on Debian/Ubuntu).

## Build and run

From the repository root:

```sh
cmake --preset vcpkg
cmake --build --preset vcpkg
./build/vcpkg/duskvtt
```

Configuration automatically installs the manifest dependencies. The `vcpkg`
preset builds Debug in `build/vcpkg`; `vcpkg-release` builds Release in
`build/vcpkg-release`. These directories are separate from older `build/`
caches. Disable tests and GoogleTest with
`cmake --preset vcpkg -DBUILD_TESTING=OFF`.

Poppler and `glslc` remain native tools, located by CMake during configuration.
For tools outside `PATH`, pass `-DPDFINFO_EXECUTABLE=/path/to/pdfinfo`,
`-DPDFTOPPM_EXECUTABLE=/path/to/pdftoppm`, or
`-DGLSLC_EXECUTABLE=/path/to/glslc`. Keep the Poppler executables available at
their configured paths when running the application.

## Tests

```sh
ctest --preset vcpkg
```

The existing helper builds and runs the DuskVTT suite with the Debug preset,
and forwards arguments to GoogleTest:

```sh
./run_tests.sh
./run_tests.sh --gtest_filter='Networking*'
```

For GPU tests on headless Linux, run with a Vulkan driver and a virtual display:

```sh
xvfb-run -a ctest --preset vcpkg
```

The ENet protocol demo is available at `build/vcpkg/event_demo`; see
[the event protocol documentation](docs/event_protocol.md). Application
behavior and manual checks are described in [CHECKPOINT.md](CHECKPOINT.md).
