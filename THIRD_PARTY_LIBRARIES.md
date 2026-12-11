# Third-party code libraries added by the DCC-parity epic (#821)

| Library | Used for | License | Pinned | Notes |
|---|---|---|---|---|
| [Manifold](https://github.com/elalish/manifold) | Mesh booleans (`qtmesh boolean`, MCP `boolean_meshes`) | Apache-2.0 | `v3.2.1` (`cmake/Manifold.cmake`) | Built statically; parallelism, 2D cross-section (Clipper2), Python/C/JS bindings and tests are off. Option `ENABLE_MANIFOLD` (default ON). |
| [Bullet Physics](https://github.com/bulletphysics/bullet3) | Rigid-body and ragdoll simulation (`qtmesh sim`, MCP `simulate_physics`) | zlib | `3.25` (`cmake/Bullet.cmake`) | Only LinearMath, BulletCollision and BulletDynamics are built (static); demos, extras, tests and Python bindings are off. Cloth is an in-house XPBD solver, not Bullet's softbody. Option `ENABLE_BULLET` (default ON). |

Neither library is linked when its option is OFF; the matching commands then report "rebuild with -DENABLE_…=ON".
