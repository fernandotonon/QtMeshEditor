# Bullet Physics (zlib) — DCC parity epic #821, Track 4 (rigid bodies, ragdoll).
# Only the three solver libraries (LinearMath, BulletCollision, BulletDynamics)
# are built, statically; demos, tests, extras, the Python bindings and the
# softbody module are off (cloth is an in-house XPBD solver, see ClothSim).
# Exposes the interface target `qtmesh_bullet`; C++ is #ifdef ENABLE_BULLET-guarded.
if(TARGET qtmesh_bullet)
    return()
endif()
include(FetchContent)
# Bullet 3.25, pinned by commit. Upstream renamed bullet3 to bullet4 and deleted
# every 3.x tag (Dec 2026), so a GIT_TAG "3.25" clone fails; the archive of the
# tagged commit still downloads (GitHub redirects the old repo name) and the
# hash guards against the tarball changing.
set(QTMESH_BULLET_COMMIT "2c204c49e56ed15ec5fcfa71d199ab6d6570b3f5")
set(QTMESH_BULLET_SHA256 "5c7f8079a9d1f5751f932ac8aa11de37bfe8dc14f0a27920c095ec87b2e5451d")
set(BUILD_BULLET2_DEMOS      OFF CACHE BOOL "" FORCE)
set(BUILD_CPU_DEMOS          OFF CACHE BOOL "" FORCE)
set(BUILD_OPENGL3_DEMOS      OFF CACHE BOOL "" FORCE)
set(BUILD_EXTRAS             OFF CACHE BOOL "" FORCE)
set(BUILD_UNIT_TESTS         OFF CACHE BOOL "" FORCE)
set(BUILD_PYBULLET           OFF CACHE BOOL "" FORCE)
set(BUILD_ENET               OFF CACHE BOOL "" FORCE)
set(BUILD_CLSOCKET           OFF CACHE BOOL "" FORCE)
set(BUILD_BULLET3            OFF CACHE BOOL "" FORCE)
set(USE_GLUT                 OFF CACHE BOOL "" FORCE)
set(INSTALL_LIBS             OFF CACHE BOOL "" FORCE)
set(INSTALL_CMAKE_FILES      OFF CACHE BOOL "" FORCE)
set(USE_DOUBLE_PRECISION     OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS        OFF CACHE BOOL "" FORCE)
FetchContent_Declare(qtmesh_bullet_src
    URL      https://github.com/bulletphysics/bullet3/archive/${QTMESH_BULLET_COMMIT}.tar.gz
    URL_HASH SHA256=${QTMESH_BULLET_SHA256}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
# Bullet 3.25 declares cmake_minimum_required < 3.5, which CMake 4 rejects.
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
FetchContent_MakeAvailable(qtmesh_bullet_src)
add_library(qtmesh_bullet INTERFACE)
target_link_libraries(qtmesh_bullet INTERFACE BulletDynamics BulletCollision LinearMath)
target_include_directories(qtmesh_bullet SYSTEM INTERFACE "${qtmesh_bullet_src_SOURCE_DIR}/src")
