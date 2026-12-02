# DuskVTT

DuskVTT is a C++20 virtual tabletop built on DuskUI, DuskGPU, and SDL3.

## Requirements

- A C++20 compiler, CMake 3.21 or newer, Ninja, and Git.
- A bootstrapped [vcpkg](https://github.com/microsoft/vcpkg) checkout with
  `VCPKG_ROOT` set to its path.
- DuskUI in `external/duskui`, with DuskGPU in
  `external/duskui/external/duskgpu`.
- `glslc` on `PATH` to compile the shaders during the build.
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
On Windows, use [Poppler for Windows](https://github.com/oschwartz10612/poppler-windows/releases)
and set `POPPLER_ROOT` to the extracted `poppler-<version>` directory or add
its `Library/bin` directory to `PATH`. Xpdf's `pdftoppm` lacks the PNG and
scaling options DuskVTT uses.
For tools outside `PATH`, pass `-DPDFINFO_EXECUTABLE=/path/to/pdfinfo`,
`-DPDFTOPPM_EXECUTABLE=/path/to/pdftoppm`, or
`-DGLSLC_EXECUTABLE=/path/to/glslc`.

### Share a Windows build

Install the Release build to an empty staging folder. Use your actual build
directory in the command below (`build` for an existing Visual Studio build).

```powershell
cmake --install build/vcpkg-release --config Release --prefix build/DuskVTT
```

Zip the installed folder and share the whole ZIP. DuskVTT loads `assets/`
and the precompiled `shaders/` next to `duskvtt.exe`. Keep the supplied DLLs
and shader directories alongside the executable after extracting.

On Windows, DuskVTT checks for Poppler when it starts. If the tools are
missing, it downloads Poppler for Windows x64 in the background and installs
it in the `poppler` folder beside `duskvtt.exe`. An existing Poppler installation
on `PATH` works offline. If the download fails, opening a PDF retries it.

The `pdf-dependencies.conf` file beside the executable contains the archive's
HTTPS `url` and lowercase `sha256` checksum. Update both values together when
changing the source. The ZIP must contain `Library/bin/pdfinfo.exe` and
`Library/bin/pdftoppm.exe`, with their DLLs.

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
