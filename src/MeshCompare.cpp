#include "MeshCompare.h"

#include "CLIPipeline.h"
#include "MapBakerCLI.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <tuple>

namespace MeshCompare {
namespace {

using Vec = Ogre::Vector3;

Vec vertexOf(const MapBaker::Mesh& m, size_t tri, int k) { return m.positions[m.indices[tri * 3 + size_t(k)]]; }

// Closest point on triangle (Ericson, Real-Time Collision Detection 5.1.5), returned as a distance.
double pointTriangleDistance(const Vec& p, const Vec& a, const Vec& b, const Vec& c)
{
    const Vec ab = b - a, ac = c - a, ap = p - a;
    if (ab.crossProduct(ac).squaredLength() <= 1e-20f * std::max(1.0f, ab.squaredLength() * ac.squaredLength())) {
        // Collapsed triangle: it is a segment or a point, and the barycentric formulas below would divide by zero.
        const auto segment = [&p](const Vec& s, const Vec& e) {
            const Vec d = e - s;
            const float len2 = d.squaredLength();
            const float t = len2 > 0 ? std::clamp((p - s).dotProduct(d) / len2, 0.0f, 1.0f) : 0.0f;
            return double((p - (s + d * t)).length());
        };
        return std::min({segment(a, b), segment(b, c), segment(a, c)});
    }
    const float d1 = ab.dotProduct(ap), d2 = ac.dotProduct(ap);
    if (d1 <= 0 && d2 <= 0) return double((p - a).length());
    const Vec bp = p - b;
    const float d3 = ab.dotProduct(bp), d4 = ac.dotProduct(bp);
    if (d3 >= 0 && d4 <= d3) return double((p - b).length());
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) {
        const float v = d1 / (d1 - d3);
        return double((p - (a + ab * v)).length());
    }
    const Vec cp = p - c;
    const float d5 = ab.dotProduct(cp), d6 = ac.dotProduct(cp);
    if (d6 >= 0 && d5 <= d6) return double((p - c).length());
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) {
        const float w = d2 / (d2 - d6);
        return double((p - (a + ac * w)).length());
    }
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) {
        const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return double((p - (b + (c - b) * w)).length());
    }
    const float denom = 1.0f / (va + vb + vc);
    const float v = vb * denom, w = vc * denom;
    return double((p - (a + ab * v + ac * w)).length());
}

// Uniform grid over a mesh's triangles for exact nearest-triangle queries.
class TriangleGrid {
public:
    explicit TriangleGrid(const MapBaker::Mesh& mesh) : m_mesh(mesh)
    {
        const Stats s = statsOf(mesh);
        m_min = s.boundsMin;
        const Vec size = s.boundsMax - s.boundsMin;
        const float longest = std::max({size.x, size.y, size.z, 1e-6f});
        const size_t tris = mesh.indices.size() / 3;
        m_res = std::clamp(int(std::cbrt(double(tris) / 2.0)), 1, 64);
        m_cell = longest / float(m_res);
        for (int i = 0; i < 3; ++i) m_dim[i] = std::clamp(int(std::floor(size[size_t(i)] / m_cell)) + 1, 1, m_res + 1);
        m_cells.resize(size_t(m_dim[0]) * size_t(m_dim[1]) * size_t(m_dim[2]));
        for (size_t t = 0; t < tris; ++t) {
            Vec lo = vertexOf(mesh, t, 0), hi = lo;
            for (int k = 1; k < 3; ++k) { lo.makeFloor(vertexOf(mesh, t, k)); hi.makeCeil(vertexOf(mesh, t, k)); }
            int c0[3], c1[3];
            for (int i = 0; i < 3; ++i) { c0[i] = cellIndex(lo[size_t(i)], i); c1[i] = cellIndex(hi[size_t(i)], i); }
            for (int z = c0[2]; z <= c1[2]; ++z)
                for (int y = c0[1]; y <= c1[1]; ++y)
                    for (int x = c0[0]; x <= c1[0]; ++x) m_cells[slot(x, y, z)].push_back(uint32_t(t));
        }
    }

    double nearest(const Vec& p) const
    {
        // Work from the query point clamped into the grid. Any point x of the grid is at least
        // sqrt(outside^2 + |q - x|^2) from p, which bounds what the unvisited rings can still offer.
        int cell[3];
        double outside = 0.0;
        for (int i = 0; i < 3; ++i) {
            const float rel = p[size_t(i)] - m_min[size_t(i)];
            const float hiEdge = m_cell * float(m_dim[i]);
            if (rel < 0) outside += double(rel) * double(rel);
            else if (rel > hiEdge) outside += double(rel - hiEdge) * double(rel - hiEdge);
            cell[i] = cellIndex(p[size_t(i)], i);
        }
        double best = std::numeric_limits<double>::max();
        const int maxRing = std::max({m_dim[0], m_dim[1], m_dim[2]});
        for (int ring = 0; ring <= maxRing; ++ring) {
            const int lo[3] = {std::max(cell[0] - ring, 0), std::max(cell[1] - ring, 0), std::max(cell[2] - ring, 0)};
            const int hi[3] = {std::min(cell[0] + ring, m_dim[0] - 1), std::min(cell[1] + ring, m_dim[1] - 1),
                               std::min(cell[2] + ring, m_dim[2] - 1)};
            for (int z = lo[2]; z <= hi[2]; ++z)
                for (int y = lo[1]; y <= hi[1]; ++y) {
                    const bool shellRow = std::abs(z - cell[2]) == ring || std::abs(y - cell[1]) == ring;
                    // Interior rows of the shell only own their two end cells.
                    const int step = shellRow ? 1 : std::max(1, 2 * ring);
                    for (int x = shellRow ? lo[0] : cell[0] - ring; x <= hi[0]; x += step) {
                        if (x < lo[0]) continue;
                        for (uint32_t t : m_cells[slot(x, y, z)])
                            best = std::min(best, pointTriangleDistance(p, vertexOf(m_mesh, t, 0), vertexOf(m_mesh, t, 1),
                                                                         vertexOf(m_mesh, t, 2)));
                    }
                }
            const double reach = double(ring) * double(m_cell);
            if (best <= std::sqrt(outside * outside + reach * reach)) break;
        }
        return best;
    }

private:
    int cellIndex(float coordinate, int axis) const
    {
        return std::clamp(int(std::floor((coordinate - m_min[size_t(axis)]) / m_cell)), 0, m_dim[axis] - 1);
    }
    size_t slot(int x, int y, int z) const { return (size_t(z) * size_t(m_dim[1]) + size_t(y)) * size_t(m_dim[0]) + size_t(x); }

    const MapBaker::Mesh& m_mesh;
    Vec m_min = Vec::ZERO;
    float m_cell = 1.0f;
    int m_res = 1;
    int m_dim[3] = {1, 1, 1};
    std::vector<std::vector<uint32_t>> m_cells;
};

double triangleArea(const MapBaker::Mesh& m, size_t t)
{
    return 0.5 * double((vertexOf(m, t, 1) - vertexOf(m, t, 0)).crossProduct(vertexOf(m, t, 2) - vertexOf(m, t, 0)).length());
}

double halton(uint32_t index, uint32_t base)
{
    double f = 1.0, r = 0.0;
    for (uint32_t i = index; i > 0; i /= base) { f /= double(base); r += f * double(i % base); }
    return r;
}

// Deterministic samples: a share of the vertices first, then area-weighted low-discrepancy points.
std::vector<Vec> sampleSurface(const MapBaker::Mesh& m, int maxSamples)
{
    std::vector<Vec> out;
    const size_t tris = m.indices.size() / 3;
    if (tris == 0 || maxSamples <= 0) return out;
    std::vector<double> cumulative(tris);
    double total = 0.0;
    for (size_t t = 0; t < tris; ++t) { total += triangleArea(m, t); cumulative[t] = total; }
    // Only vertices a triangle uses lie on the surface; unused buffer entries must not count as deviation.
    std::vector<uint32_t> used(m.indices.begin(), m.indices.end());
    std::sort(used.begin(), used.end());
    used.erase(std::unique(used.begin(), used.end()), used.end());
    const size_t stride = std::max<size_t>(1, used.size() / std::max<size_t>(1, size_t(maxSamples) / 2));
    for (size_t v = 0; v < used.size() && out.size() < size_t(maxSamples) / 2; v += stride) out.push_back(m.positions[used[v]]);
    const size_t remaining = size_t(maxSamples) - out.size();
    for (size_t i = 0; i < remaining; ++i) {
        const double pick = total > 0 ? halton(uint32_t(i + 1), 2) * total : 0.0;
        const size_t t = std::min<size_t>(size_t(std::lower_bound(cumulative.begin(), cumulative.end(), pick) - cumulative.begin()), tris - 1);
        double u = halton(uint32_t(i + 1), 3), v = halton(uint32_t(i + 1), 5);
        if (u + v > 1.0) { u = 1.0 - u; v = 1.0 - v; }
        out.push_back(vertexOf(m, t, 0) + (vertexOf(m, t, 1) - vertexOf(m, t, 0)) * float(u) +
                      (vertexOf(m, t, 2) - vertexOf(m, t, 0)) * float(v));
    }
    return out;
}

OneWay oneWay(const MapBaker::Mesh& from, const MapBaker::Mesh& to, int maxSamples)
{
    OneWay r;
    const TriangleGrid grid(to);
    double sum = 0.0, sumSquares = 0.0;
    for (const Vec& p : sampleSurface(from, maxSamples)) {
        const double d = grid.nearest(p);
        sum += d;
        sumSquares += d * d;
        r.max = std::max(r.max, d);
        ++r.samples;
    }
    if (r.samples > 0) { r.mean = sum / r.samples; r.rms = std::sqrt(sumSquares / r.samples); }
    return r;
}

} // namespace

Stats statsOf(const MapBaker::Mesh& mesh)
{
    Stats s;
    s.vertices = int(mesh.positions.size());
    s.triangles = int(mesh.indices.size() / 3);
    // The importer pads missing UVs with zeros, so a mesh whose UVs are all zero has none.
    s.hasUvs = std::any_of(mesh.uvs.begin(), mesh.uvs.end(), [](const Ogre::Vector2& uv) { return uv.x != 0.0f || uv.y != 0.0f; });
    s.hasNormals = !mesh.normals.empty();
    s.submeshMaterials = int(std::set<int>(mesh.triMaterial.begin(), mesh.triMaterial.end()).size());
    if (!mesh.positions.empty()) {
        s.boundsMin = s.boundsMax = mesh.positions.front();
        for (const Vec& p : mesh.positions) { s.boundsMin.makeFloor(p); s.boundsMax.makeCeil(p); }
    }
    // Edges are counted on welded positions so UV seams and flat-shading splits are not holes.
    std::map<std::tuple<float, float, float>, int> weld;
    std::vector<int> welded(mesh.positions.size());
    for (size_t i = 0; i < mesh.positions.size(); ++i) {
        const Vec& p = mesh.positions[i];
        welded[i] = weld.emplace(std::make_tuple(p.x, p.y, p.z), int(weld.size())).first->second;
    }
    std::map<std::pair<int, int>, int> edges;
    for (size_t t = 0; t < size_t(s.triangles); ++t) {
        const uint32_t i0 = mesh.indices[t * 3], i1 = mesh.indices[t * 3 + 1], i2 = mesh.indices[t * 3 + 2];
        const double area = triangleArea(mesh, t);
        s.surfaceArea += area;
        const int w[3] = {welded[i0], welded[i1], welded[i2]};
        if (area <= 0.0 || w[0] == w[1] || w[1] == w[2] || w[0] == w[2]) { ++s.degenerateTriangles; continue; }
        for (int k = 0; k < 3; ++k) {
            const int x = w[k], y = w[(k + 1) % 3];
            ++edges[{std::min(x, y), std::max(x, y)}];
        }
    }
    for (const auto& e : edges) {
        if (e.second == 1) ++s.boundaryEdges;
        else if (e.second > 2) ++s.nonManifoldEdges;
    }
    return s;
}

double nearestDistanceBruteForce(const MapBaker::Mesh& mesh, const Ogre::Vector3& p)
{
    double best = std::numeric_limits<double>::max();
    for (size_t t = 0; t < mesh.indices.size() / 3; ++t)
        best = std::min(best, pointTriangleDistance(p, vertexOf(mesh, t, 0), vertexOf(mesh, t, 1), vertexOf(mesh, t, 2)));
    return best;
}

Result compare(const MapBaker::Mesh& a, const MapBaker::Mesh& b, int maxSamples)
{
    Result r;
    if (a.indices.size() < 3 || b.indices.size() < 3) { r.error = QStringLiteral("both meshes need at least one triangle"); return r; }
    for (const MapBaker::Mesh* m : {&a, &b})
        for (uint32_t i : m->indices)
            if (i >= m->positions.size()) { r.error = QStringLiteral("a triangle index is out of range"); return r; }
    r.a = statsOf(a);
    r.b = statsOf(b);
    Ogre::Vector3 lo = r.a.boundsMin, hi = r.a.boundsMax;
    lo.makeFloor(r.b.boundsMin);
    hi.makeCeil(r.b.boundsMax);
    r.normalizedBy = double((hi - lo).length());
    r.aToB = oneWay(a, b, maxSamples);
    r.bToA = oneWay(b, a, maxSamples);
    const double mean = 0.5 * (r.aToB.mean + r.bToA.mean), hausdorff = std::max(r.aToB.max, r.bToA.max);
    if (r.normalizedBy > 0) { r.meanPct = 100.0 * mean / r.normalizedBy; r.maxPct = 100.0 * hausdorff / r.normalizedBy; }
    r.sameTopologyCounts = r.a.vertices == r.b.vertices && r.a.triangles == r.b.triangles;
    r.identical = r.sameTopologyCounts && r.normalizedBy > 0 && hausdorff <= 1e-5 * r.normalizedBy;
    r.ok = true;
    return r;
}

namespace {
QJsonArray vec(const Ogre::Vector3& v) { return {double(v.x), double(v.y), double(v.z)}; }
QJsonObject statsJson(const Stats& s)
{
    return {{"vertices", s.vertices}, {"triangles", s.triangles}, {"materials", s.submeshMaterials},
            {"surfaceArea", s.surfaceArea}, {"boundsMin", vec(s.boundsMin)}, {"boundsMax", vec(s.boundsMax)},
            {"diagonal", s.diagonal()}, {"degenerateTriangles", s.degenerateTriangles},
            {"boundaryEdges", s.boundaryEdges}, {"nonManifoldEdges", s.nonManifoldEdges},
            {"hasUvs", s.hasUvs}, {"hasNormals", s.hasNormals}};
}
QJsonObject wayJson(const OneWay& w) { return {{"samples", w.samples}, {"mean", w.mean}, {"rms", w.rms}, {"max", w.max}}; }
} // namespace

QJsonObject toJson(const Result& r)
{
    QJsonObject changed;
    const auto diff = [&](const char* key, double x, double y) {
        if (x != y) changed[QLatin1String(key)] = QJsonArray{x, y};
    };
    diff("vertices", r.a.vertices, r.b.vertices);
    diff("triangles", r.a.triangles, r.b.triangles);
    diff("materials", r.a.submeshMaterials, r.b.submeshMaterials);
    diff("surfaceArea", r.a.surfaceArea, r.b.surfaceArea);
    diff("degenerateTriangles", r.a.degenerateTriangles, r.b.degenerateTriangles);
    diff("boundaryEdges", r.a.boundaryEdges, r.b.boundaryEdges);
    diff("nonManifoldEdges", r.a.nonManifoldEdges, r.b.nonManifoldEdges);
    return {{"schema", "qtmesh-mesh-compare-v1"},
            {"identical", r.identical},
            {"sameTopologyCounts", r.sameTopologyCounts},
            {"changed", changed},
            {"before", statsJson(r.a)},
            {"after", statsJson(r.b)},
            {"deviation", QJsonObject{{"beforeToAfter", wayJson(r.aToB)},
                                      {"afterToBefore", wayJson(r.bToA)},
                                      {"normalizedBy", r.normalizedBy},
                                      {"meanPercent", r.meanPct},
                                      {"maxPercent", r.maxPct}}}};
}

QString toText(const Result& r)
{
    if (!r.ok) return r.error;
    return QStringLiteral("%1\n  A: %2 vertices, %3 triangles, %4 boundary edges, %5 degenerate\n"
                          "  B: %6 vertices, %7 triangles, %8 boundary edges, %9 degenerate\n"
                          "  deviation: mean %10%, max %11% of the %12 bounding diagonal\n")
        .arg(r.identical ? QStringLiteral("Meshes are identical") : QStringLiteral("Meshes differ"))
        .arg(r.a.vertices).arg(r.a.triangles).arg(r.a.boundaryEdges).arg(r.a.degenerateTriangles)
        .arg(r.b.vertices).arg(r.b.triangles).arg(r.b.boundaryEdges).arg(r.b.degenerateTriangles)
        .arg(r.meanPct, 0, 'f', 4).arg(r.maxPct, 0, 'f', 4).arg(r.normalizedBy, 0, 'g', 5);
}

} // namespace MeshCompare

namespace MeshCompareCLI {
namespace {
bool loadWorldMesh(const QString& path, MapBaker::Mesh* mesh, QString* error)
{
    const auto entities = MapBakerCLI::loadNewEntities(path, error);
    if (entities.empty()) return false;
    for (Ogre::Entity* e : entities) {
        MapBaker::Mesh part;
        if (!MapBakerCLI::meshFromEntity(e, &part, error)) return false;
        MapBaker::appendMesh(*mesh, part);
    }
    return true;
}
void usage()
{
    CLIPipeline::writeCliError(QStringLiteral(
        "Usage: qtmesh mesh-compare <a> <b> [-o report.json] [--samples N] [--json]\n"
        "  Reports counts, boundary/degenerate edges and the two-way surface deviation between two meshes\n"
        "  (world space, % of the union bounding diagonal). Writes JSON with -o or --json.\n"));
}
} // namespace

int run(int argc, char* argv[])
{
    QStringList files;
    QString out;
    bool json = false;
    int samples = 50000;
    for (int i = 1; i < argc; ++i) {
        const QString a(argv[i]);
        if (a == "mesh-compare" || a == "--cli" || a == "--no-telemetry" || a == "--verbose") continue;
        if (a == "--json") { json = true; continue; }
        if ((a == "-o" || a == "--output") && i + 1 < argc) { out = argv[++i]; continue; }
        if (a == "--samples" && i + 1 < argc) {
            bool ok = false;
            samples = QString(argv[++i]).toInt(&ok);
            if (!ok || samples < 100 || samples > 2000000) { CLIPipeline::writeCliError(QStringLiteral("Error: --samples must be 100..2000000\n")); return 2; }
            continue;
        }
        if (!a.startsWith('-')) { files << a; continue; }
        usage();
        return 2;
    }
    if (files.size() != 2) { usage(); return 2; }
    MapBaker::Mesh a, b;
    QString error;
    if (!loadWorldMesh(files[0], &a, &error)) { CLIPipeline::writeCliError(QStringLiteral("A: %1\n").arg(error)); return 1; }
    if (!loadWorldMesh(files[1], &b, &error)) { CLIPipeline::writeCliError(QStringLiteral("B: %1\n").arg(error)); return 1; }
    const MeshCompare::Result r = MeshCompare::compare(a, b, samples);
    if (!r.ok) { CLIPipeline::writeCliError(QStringLiteral("Error: %1\n").arg(r.error)); return 1; }
    const QByteArray bytes = QJsonDocument(MeshCompare::toJson(r)).toJson(QJsonDocument::Indented);
    if (!out.isEmpty()) {
        QSaveFile file(out);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
            CLIPipeline::writeCliError(QStringLiteral("Error: cannot write %1\n").arg(out));
            return 1;
        }
    }
    CLIPipeline::writeOutput(json || out.isEmpty() ? QString::fromUtf8(bytes) : MeshCompare::toText(r));
    return 0;
}

} // namespace MeshCompareCLI
