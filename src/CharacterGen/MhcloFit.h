#ifndef CHARACTERGEN_MHCLOFIT_H
#define CHARACTERGEN_MHCLOFIT_H

// MakeHuman ".mhclo" asset fitting (pure data): clothes, hair, eyes, teeth, eyebrows... are authored on the MakeHuman base mesh
// and bound to it vertex by vertex (one base vertex, or three with barycentric-style weights and an offset in the scaled body
// frame). Fitting an asset to a SHAPED body is evaluating that binding on the shaped vertices:
//     p = sum_i w_i * shaped[v_i] + offset * (scale_x, scale_y, scale_z)
//     scale_axis = |shaped[a].axis - shaped[b].axis| / denominator      (the x_scale / y_scale / z_scale lines)
// The format is documented by the MPFB / MakeHuman projects (the assets are CC0); this is our own reader.

#include <QByteArray>
#include <QString>

#include <array>
#include <cstdint>
#include <vector>

namespace CharacterGen {
namespace Mhclo {

struct Vertex {
    std::array<int32_t, 3> v{0, 0, 0};
    std::array<float, 3> w{1.0f, 0.0f, 0.0f};
    std::array<float, 3> offset{0.0f, 0.0f, 0.0f};
    int count = 1;   ///< 1 = bound to a single base vertex
};

struct Asset {
    QString name, objFile, material;
    std::vector<Vertex> verts;
    std::array<std::array<int32_t, 2>, 3> scaleVerts{};   ///< x, y, z: the two base vertices whose distance scales the offsets
    std::array<float, 3> scaleDen{1.0f, 1.0f, 1.0f};
    std::vector<int32_t> deleteVerts;                      ///< base vertices the asset hides (body faces using them are dropped)
};

/// Parse the text of a `.mhclo`. False + `error` when it is malformed (no `verts` block, a bad number, ...).
bool parse(const QByteArray& text, Asset& out, QString* error = nullptr);

struct ObjMesh {
    std::vector<float> positions;     ///< 3 per vertex
    std::vector<float> texcoords;     ///< 2 per uv
    std::vector<int32_t> faceSize, faceVertex, faceUv;   ///< concatenated corners; faceUv entries are -1 when the corner has no uv
};
/// Minimal Wavefront OBJ reader (v, vt, f with v, v/vt, v/vt/vn, v//vn; n-gons kept).
bool parseObj(const QByteArray& text, ObjMesh& out, QString* error = nullptr);

/// Positions of the asset vertices on `shaped` (3 floats per base vertex, any unit; the result is in the same unit). Empty when a
/// binding points outside `shaped`.
std::vector<float> fit(const Asset& a, const std::vector<float>& shaped);

/// How a per-base-vertex displacement field (3 floats per base vertex) moves the asset's vertices: the binding weights applied to
/// the field (the offsets and scales do not change with a small displacement).
std::vector<float> fitDelta(const Asset& a, const std::vector<float>& baseDelta);

}  // namespace Mhclo
}  // namespace CharacterGen

#endif
