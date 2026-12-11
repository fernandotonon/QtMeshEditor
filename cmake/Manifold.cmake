# Manifold (Apache-2.0) mesh booleans — DCC parity epic #821, Track 2.
# Guaranteed-manifold CSG; the reason CGAL (GPL) is never needed. Built
# statically with parallelism, Python/C bindings, tests and the 2D cross-section
# module (Clipper2) all off: the editor only needs 3D union/difference/intersect.
# Exposes the imported target `qtmesh_manifold`; C++ is #ifdef ENABLE_MANIFOLD-guarded.
if(TARGET qtmesh_manifold)
    return()
endif()
include(FetchContent)
set(QTMESH_MANIFOLD_TAG "v3.2.1" CACHE STRING "Manifold git tag")
set(MANIFOLD_PAR           OFF CACHE BOOL "" FORCE)
set(MANIFOLD_CROSS_SECTION OFF CACHE BOOL "" FORCE)
set(MANIFOLD_TEST          OFF CACHE BOOL "" FORCE)
set(MANIFOLD_PYBIND        OFF CACHE BOOL "" FORCE)
set(MANIFOLD_CBIND         OFF CACHE BOOL "" FORCE)
set(MANIFOLD_JSBIND        OFF CACHE BOOL "" FORCE)
set(MANIFOLD_EXPORT        OFF CACHE BOOL "" FORCE)
set(MANIFOLD_DEBUG         OFF CACHE BOOL "" FORCE)
FetchContent_Declare(qtmesh_manifold_src
    GIT_REPOSITORY https://github.com/elalish/manifold.git
    GIT_TAG        ${QTMESH_MANIFOLD_TAG}
    GIT_SHALLOW    TRUE)
set(_qtmesh_saved_bsl ${BUILD_SHARED_LIBS})
set(BUILD_SHARED_LIBS OFF)
FetchContent_MakeAvailable(qtmesh_manifold_src)
set(BUILD_SHARED_LIBS ${_qtmesh_saved_bsl})
add_library(qtmesh_manifold INTERFACE)
target_link_libraries(qtmesh_manifold INTERFACE manifold)
