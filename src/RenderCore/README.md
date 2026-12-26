# Studio rendering backends

[User controls](../../docs/studio/cinematic.md#ray-tracing) · [Tracking issue](https://github.com/fernandotonon/QtMeshEditor/issues/1222)

## Build and selection

The application and UnitTests link optional static backend targets. No shader
files or GPU runtimes need to be copied into a release. The system supplies
the GPU driver. CPU tracing and Ogre rasterization remain available when the
optional targets are disabled.

* macOS builds enable `QTMESH_ENABLE_METAL_TRACE` by default. Use a macOS 11+
  SDK. The worker checks OS availability and device ray tracing support before
  compiling the embedded Metal kernel. Set the option to OFF for CPU-only builds.
* `-DQTMESH_ENABLE_VULKAN_TRACE=ON` requires Vulkan-Hpp with RAII support
  and glslangValidator or glslang at build time. The build embeds SPIR-V.
  Runtime selection is explicit. The loader is opened on demand. The device
  needs Vulkan 1.2, buffer device addresses, acceleration structures, deferred
  host operations, ray queries and a compute queue. This path targets multiple
  vendors, including NVIDIA. It avoids an extra vendor SDK and a second shader
  implementation. No OptiX implementation or performance comparison is included.
* `QTMESH_TRACE_BACKEND=auto|cpu|metal|vulkan` overrides the project setting.
  Automatic selection currently tries Metal on macOS. A failed GPU frame is
  discarded and retried on CPU. Cancellation never triggers a retry.
  `QTMESH_TRACE_PROFILE=1` logs CPU snapshot time, trace plus filtering time,
  and elapsed scene time before movie encoding. Monitor stderr for the device
  and fallback reason. The CPU snapshot includes BVH construction on CPU.
  GPU trace time includes scene packing, upload, acceleration and readback.

## Boundaries

The Studio worker evaluates animation, lattice deformation, lights and materials
in Ogre. CinematicTrace packs immutable triangles and a per-job texture atlas.
TraceBackend defines the shared C++ layout. TraceKernel.inc is compiled as Metal
or GLSL with backend-specific intersection operations. Preserve 16-byte field
alignment and the 128-byte camera push constant budget when changing the ABI.
The triangle positions are unindexed. The fourth component of each first
corner holds cumulative emitted power. Normal and UV records are indexed.
The camera up vector's fourth component holds the emitter search count and the
mode bit mask selects full tracing and adaptive sampling. The CPU owns the
joint bilateral filter, compositing and color pipeline for every device.

Metal reuses the acceleration structure for identical position buffers,
refits changed positions for up to 32 updates, then rebuilds. A different
triangle count forces a rebuild. The Vulkan implementation builds BLAS and TLAS
per snapshot and uses host-visible inputs. Benchmark staging, caching and
refits on discrete hardware before promoting it to automatic selection.

## Interactive compatibility

The QML shell uses Qt Quick software composition. The editor and hidden CLI
hosts pass native QWindow handles to Ogre. Manager reports the available
plugins and permits `QTMESH_OGRE_RENDERER=auto|gl|gl3`. OgreWindow centralizes
the native handle convention. OgreCapture reads the bound OpenGL target.
DepthCapture converts normalized depth into positive view distances.
A new adapter must handle row order, synchronization, reverse depth and
multisampling before enabling masks, focus, shadows and conditioning passes.

The local Ogre SDK has GL and GL3+ plugins. The checked-out Ogre Metal
implementation expects an NSWindow and attaches a view across its content.
Qt supplies an NSView. A candidate upstream change would support an embedded
NSView and track its bounds rather than the parent window. D3D11 accepts HWND.
The Vulkan window code uses native surface handles and requires an additional
display handle for Wayland. The current Linux host selects X11. Each new
viewport adapter still needs RTSS and custom shader checks, picking, resize,
preview, offscreen capture and export tests. No native viewport is enabled.

## Verification

Run the standalone tests with a C++17 compiler. Pass `required` after the device
name to fail if the requested backend cannot initialize.

```sh
c++ -std=c++17 tests/trace_backend.cpp -o /tmp/trace-test
/tmp/trace-test
cmake -S src/RenderCore -B build-vk
cmake --build build-vk
c++ -std=c++17 -DQTMESH_VULKAN_TRACE tests/trace_backend.cpp build-vk/libqtmesh_vulkan_trace.a -ldl -o /tmp/trace-vk
/tmp/trace-vk vulkan required
QTMESH_TEST_LINEAR_LIGHT=1 QTMESH_REQUIRE_GPU=metal python3 tests/cinematic_smoke.py build/bin/qtmesh build/bin/qtmesh-studio-render
```

The last command expects a built macOS app and FFmpeg. Substitute vulkan for
a Vulkan-enabled host. The mirror light is outside the camera frustum.
The standalone test also checks cancellation, stationary geometry, moving
geometry and odd dispatch dimensions. Linux testing used Ubuntu 24.04 amd64
in Docker with Mesa llvmpipe 25.2.8 and Vulkan validation layers. The driver
fallback and software ray query tests passed. Physical NVIDIA and Windows
validation remain outstanding.

### Observations on Apple M5

Single warm-cache local CLI runs with the private animated forge, frame 82,
640×360, 24 paths per pixel, three bounces. Wall time includes startup and
PNG output. RSS is peak process resident memory reported by macOS time -l.
GPU driver allocations may be accounted separately.

| Variant | Snapshot | Trace and filter | Wall | Peak RSS |
| --- | ---: | ---: | ---: | ---: |
| CPU | 23 ms | 8,310 ms | 9.27 s | 537 MiB |
| Metal | 14 ms | 125 ms | 1.19 s | 674 MiB |
| CPU with sampling, normal maps and scattering enabled | 32 ms | 21,329 ms | 22.34 s | 573 MiB |
| Metal with the same settings | 26 ms | 285 ms | 1.41 s | 824 MiB |

The default CPU and Metal PNGs measured 37.83 dB average RGBA PSNR in FFmpeg.
With the optional controls enabled the result was 34.67 dB. Differences include
stochastic paths, edge intersections and texture conversion. At 960×540 and
96 samples the Metal sequence took 3.70 s of scene time for frames 81–83.
Directly seeking to frame 82 produced the same PNG hash as continuous rendering.
These measurements describe this fixture only. Keep private assets outside
the repository.
