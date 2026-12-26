/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "TextMesh.h"

#include <QFont>
#include <QFontMetricsF>
#include <QPainterPath>
#include <QPolygonF>
#include <QStringList>
#include <QTransform>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace TextMesh {

using Ogre::Vector2;
using Ogre::Vector3;

float signedArea(const Contour& c)
{
    double a = 0.0;
    for (size_t i = 0, n = c.size(); i < n; ++i) {
        const Vector2& p = c[i];
        const Vector2& q = c[(i + 1) % n];
        a += double(p.x) * double(q.y) - double(q.x) * double(p.y);
    }
    return float(a * 0.5);
}

Outlines outlinesFromText(const QString& text, const QString& family, float size)
{
    Outlines out;
    if (text.trimmed().isEmpty()) { out.error = QStringLiteral("text is empty"); return out; }
    if (!(size > 0.0f) || !std::isfinite(size)) { out.error = QStringLiteral("size must be > 0"); return out; }
    if (text.size() > 2000) { out.error = QStringLiteral("text is too long (max 2000 characters)"); return out; }
    // The platform's generic "Sans Serif" is a variable system UI font on macOS whose outlines
    // overlap (the triangulator then fails on "Hello"), so an empty family picks a classic face.
#if defined(Q_OS_MACOS)
    const QString defaultFamily = QStringLiteral("Helvetica");
#elif defined(Q_OS_WIN)
    const QString defaultFamily = QStringLiteral("Arial");
#else
    const QString defaultFamily = QStringLiteral("DejaVu Sans");
#endif
    QFont font(family.isEmpty() ? defaultFamily : family);
    // Work at a large pixel size and scale down: the outline is flattened in font units, so detail is kept.
    constexpr double kEm = 200.0;
    font.setPixelSize(int(kEm));
    const QFontMetricsF fm(font);
    const double lineHeight = fm.lineSpacing() > 0 ? fm.lineSpacing() : kEm * 1.2;
    QPainterPath path;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (int i = 0; i < lines.size(); ++i)
        if (!lines[i].isEmpty()) path.addText(0.0, double(i) * lineHeight, font, lines[i]);
    if (path.isEmpty()) { out.error = QStringLiteral("the font produced no outlines for this text"); return out; }
    const double scale = double(size) / kEm;
    // Qt flattens the curves at ~0.25 px of the 200 px em, i.e. 0.1 % of the em: smooth at any practical size.
    for (const QPolygonF& poly : path.toSubpathPolygons(QTransform())) {
        Contour c;
        c.reserve(size_t(poly.size()));
        for (const QPointF& p : poly) c.push_back(Vector2(float(p.x() * scale), float(-p.y() * scale))); // Qt is Y-down
        // toSubpathPolygons repeats the first point to close the polygon
        while (c.size() > 1 && std::fabs(c.front().x - c.back().x) < 1e-7f && std::fabs(c.front().y - c.back().y) < 1e-7f) c.pop_back();
        if (c.size() >= 3) out.contours.push_back(std::move(c));
    }
    if (out.contours.empty()) out.error = QStringLiteral("the font produced no outlines for this text");
    return out;
}

namespace {

bool pointInPolygon(const Vector2& p, const Contour& poly)
{
    bool in = false;
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const Vector2& a = poly[i];
        const Vector2& b = poly[j];
        if (((a.y > p.y) != (b.y > p.y)) && (p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x)) in = !in;
    }
    return in;
}

float cross(const Vector2& a, const Vector2& b, const Vector2& c) // > 0: a->b->c turns left
{
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

bool samePos(const Vector2& a, const Vector2& b) { return std::fabs(a.x - b.x) < 1e-9f && std::fabs(a.y - b.y) < 1e-9f; }

bool inTriangle(const Vector2& a, const Vector2& b, const Vector2& c, const Vector2& p)
{
    return cross(a, b, p) >= 0.0f && cross(b, c, p) >= 0.0f && cross(c, a, p) >= 0.0f;
}

bool segmentsCross(const Vector2& a, const Vector2& b, const Vector2& c, const Vector2& d)
{
    const float d1 = cross(a, b, c), d2 = cross(a, b, d), d3 = cross(c, d, a), d4 = cross(c, d, b);
    return ((d1 > 0) != (d2 > 0)) && ((d3 > 0) != (d4 > 0)) && d1 != 0 && d2 != 0 && d3 != 0 && d4 != 0;
}

struct Shape {
    Contour outer;               // CCW
    std::vector<Contour> holes;  // CW
};

// Bridge `hole` into `ring` (indices into pts): connect the hole's rightmost vertex to a ring vertex it can
// see, duplicating both ends so the ring stays one simple loop.
bool bridgeHole(std::vector<Vector2>& pts, std::vector<uint32_t>& ring, const std::vector<uint32_t>& hole,
                const std::vector<std::vector<uint32_t>>& pending)
{
    size_t hi = 0;
    for (size_t i = 1; i < hole.size(); ++i)
        if (pts[hole[i]].x > pts[hole[hi]].x) hi = i;
    const Vector2 m = pts[hole[hi]];
    // candidates: every ring vertex, nearest first; accept the first whose segment crosses no ring/hole edge
    std::vector<size_t> order(ring.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        const Vector2 da = pts[ring[a]] - m, db = pts[ring[b]] - m;
        return da.squaredLength() < db.squaredLength();
    });
    auto blocked = [&](const Vector2& from, const Vector2& to) {
        auto test = [&](const std::vector<uint32_t>& loop) {
            for (size_t i = 0; i < loop.size(); ++i) {
                const Vector2& a = pts[loop[i]];
                const Vector2& b = pts[loop[(i + 1) % loop.size()]];
                if (samePos(a, from) || samePos(a, to) || samePos(b, from) || samePos(b, to)) continue;
                if (segmentsCross(from, to, a, b)) return true;
            }
            return false;
        };
        if (test(ring) || test(hole)) return true;
        for (const auto& other : pending) if (test(other)) return true;
        return false;
    };
    for (size_t k : order) {
        const Vector2& r = pts[ring[k]];
        if (blocked(m, r)) continue;
        // splice: ring[0..k], hole from hi around, hole[hi] again, ring[k] again, ring[k+1..]
        std::vector<uint32_t> merged;
        merged.reserve(ring.size() + hole.size() + 2);
        for (size_t i = 0; i <= k; ++i) merged.push_back(ring[i]);
        for (size_t i = 0; i < hole.size(); ++i) merged.push_back(hole[(hi + i) % hole.size()]);
        merged.push_back(hole[hi]);
        merged.push_back(ring[k]);
        for (size_t i = k + 1; i < ring.size(); ++i) merged.push_back(ring[i]);
        ring.swap(merged);
        return true;
    }
    return false;
}

bool earClip(const std::vector<Vector2>& pts, std::vector<uint32_t> ring, std::vector<uint32_t>& out)
{
    int guard = int(ring.size()) * int(ring.size()) + 16;
    while (ring.size() > 3 && guard-- > 0) {
        bool clipped = false;
        const size_t n = ring.size();
        for (size_t i = 0; i < n && !clipped; ++i) {
            const uint32_t ia = ring[(i + n - 1) % n], ib = ring[i], ic = ring[(i + 1) % n];
            const Vector2 &a = pts[ia], &b = pts[ib], &c = pts[ic];
            const float area = cross(a, b, c);
            if (area <= 1e-12f) continue; // reflex or collinear
            bool empty = true;
            for (size_t j = 0; j < n && empty; ++j) {
                const uint32_t ip = ring[j];
                if (ip == ia || ip == ib || ip == ic) continue;
                const Vector2& p = pts[ip];
                if (samePos(p, a) || samePos(p, b) || samePos(p, c)) continue; // bridge duplicates
                if (inTriangle(a, b, c, p)) empty = false;
            }
            if (!empty) continue;
            out.insert(out.end(), {ia, ib, ic});
            ring.erase(ring.begin() + long(i));
            clipped = true;
        }
        if (!clipped) { // numerically stuck: drop a collinear vertex so the loop always finishes
            bool removed = false;
            for (size_t i = 0; i < ring.size() && !removed; ++i) {
                const size_t n2 = ring.size();
                if (std::fabs(cross(pts[ring[(i + n2 - 1) % n2]], pts[ring[i]], pts[ring[(i + 1) % n2]])) <= 1e-9f) {
                    ring.erase(ring.begin() + long(i));
                    removed = true;
                }
            }
            if (!removed) return false;
        }
    }
    if (ring.size() == 3) out.insert(out.end(), {ring[0], ring[1], ring[2]});
    return true;
}

} // namespace

Triangulation triangulate(const std::vector<Contour>& input)
{
    Triangulation t;
    // clean contours
    std::vector<Contour> cs;
    for (const Contour& c : input) {
        Contour d;
        for (const Vector2& p : c)
            if (d.empty() || !samePos(d.back(), p)) d.push_back(p);
        while (d.size() > 1 && samePos(d.front(), d.back())) d.pop_back();
        if (d.size() >= 3 && std::fabs(signedArea(d)) > 1e-12f) cs.push_back(std::move(d));
    }
    if (cs.empty()) { t.error = QStringLiteral("no usable contours"); return t; }

    // nesting depth + parent
    const size_t n = cs.size();
    std::vector<int> depth(n, 0), parent(n, -1);
    for (size_t i = 0; i < n; ++i) {
        float parentArea = std::numeric_limits<float>::max();
        for (size_t j = 0; j < n; ++j) {
            if (i == j || std::fabs(signedArea(cs[j])) <= std::fabs(signedArea(cs[i]))) continue;
            if (!pointInPolygon(cs[i][0], cs[j])) continue;
            ++depth[i];
            if (std::fabs(signedArea(cs[j])) < parentArea) { parentArea = std::fabs(signedArea(cs[j])); parent[i] = int(j); }
        }
    }
    std::vector<Shape> shapes;
    std::vector<int> shapeOf(n, -1);
    for (size_t i = 0; i < n; ++i) {
        if (depth[i] % 2) continue;
        Shape s;
        s.outer = cs[i];
        if (signedArea(s.outer) < 0) std::reverse(s.outer.begin(), s.outer.end());
        shapeOf[i] = int(shapes.size());
        shapes.push_back(std::move(s));
    }
    for (size_t i = 0; i < n; ++i) {
        if (!(depth[i] % 2)) continue;
        // an odd-depth contour is a hole of its parent (which is an outer shape)
        const int p = parent[i];
        if (p < 0 || shapeOf[size_t(p)] < 0) continue;
        Contour h = cs[i];
        if (signedArea(h) > 0) std::reverse(h.begin(), h.end());
        shapes[size_t(shapeOf[size_t(p)])].holes.push_back(std::move(h));
        ++t.holes;
    }
    t.shapes = int(shapes.size());

    for (Shape& s : shapes) {
        const uint32_t base = uint32_t(t.points.size());
        std::vector<uint32_t> ring;
        for (const Vector2& p : s.outer) { ring.push_back(uint32_t(t.points.size())); t.points.push_back(p); }
        std::vector<std::vector<uint32_t>> holes;
        for (const Contour& h : s.holes) {
            std::vector<uint32_t> hr;
            for (const Vector2& p : h) { hr.push_back(uint32_t(t.points.size())); t.points.push_back(p); }
            holes.push_back(std::move(hr));
        }
        // right-most holes first so earlier bridges do not block later ones
        std::sort(holes.begin(), holes.end(), [&](const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
            auto maxX = [&](const std::vector<uint32_t>& h) { float m = -1e30f; for (uint32_t i : h) m = std::max(m, t.points[i].x); return m; };
            return maxX(a) > maxX(b);
        });
        for (size_t hi = 0; hi < holes.size(); ++hi) {
            const std::vector<std::vector<uint32_t>> pending(holes.begin() + long(hi) + 1, holes.end());
            if (!bridgeHole(t.points, ring, holes[hi], pending)) { t.error = QStringLiteral("could not connect a hole to its outline"); return t; }
        }
        if (!earClip(t.points, ring, t.indices)) { t.error = QStringLiteral("triangulation failed (self-intersecting outline?)"); return t; }
        Q_UNUSED(base);
    }
    return t;
}

MeshResult extrude(const std::vector<Contour>& contours, const ExtrudeOptions& o)
{
    MeshResult r;
    if (!(o.depth > 0.0f) || !std::isfinite(o.depth)) { r.error = QStringLiteral("depth must be > 0"); return r; }
    Triangulation tri = triangulate(contours);
    if (!tri.ok()) { r.error = tri.error.isEmpty() ? QStringLiteral("nothing to extrude") : tri.error; return r; }

    Vector2 shift(0, 0);
    if (o.center) {
        Vector2 lo(1e30f, 1e30f), hi(-1e30f, -1e30f);
        for (const Vector2& p : tri.points) { lo.x = std::min(lo.x, p.x); lo.y = std::min(lo.y, p.y); hi.x = std::max(hi.x, p.x); hi.y = std::max(hi.y, p.y); }
        shift = Vector2(-(lo.x + hi.x) * 0.5f, -(lo.y + hi.y) * 0.5f);
    }
    const float zf = o.depth * 0.5f, zb = -o.depth * 0.5f;
    const float bevel = std::clamp(o.bevel, 0.0f, o.depth * 0.49f);
    EditableSubMesh& m = r.mesh;
    auto addVertex = [&](const Vector3& p, const Vector3& n, const Ogre::Vector2& uv) {
        EditableVertex v;
        v.position = p; v.normal = n; v.uv = uv;
        v.hasNormal = true; v.hasUV = true;
        m.vertices.push_back(v);
        return uint32_t(m.vertices.size() - 1);
    };
    auto addTri = [&](uint32_t a, uint32_t b, uint32_t c) { EditableTriangle t; t.indices[0] = a; t.indices[1] = b; t.indices[2] = c; m.triangles.push_back(t); };

    // walls: re-derive oriented contours (outer CCW, holes CW) so the outward normal is always (dy, -dx)
    std::vector<Contour> oriented;
    {
        std::vector<Contour> cs;
        for (const Contour& c : contours) {
            Contour d;
            for (const Vector2& p : c) if (d.empty() || !samePos(d.back(), p)) d.push_back(p);
            while (d.size() > 1 && samePos(d.front(), d.back())) d.pop_back();
            if (d.size() >= 3 && std::fabs(signedArea(d)) > 1e-12f) cs.push_back(std::move(d));
        }
        std::vector<int> depths(cs.size(), 0); // nesting depth first, on untouched contours
        for (size_t i = 0; i < cs.size(); ++i)
            for (size_t j = 0; j < cs.size(); ++j)
                if (i != j && std::fabs(signedArea(cs[j])) > std::fabs(signedArea(cs[i])) && pointInPolygon(cs[i][0], cs[j])) ++depths[i];
        for (size_t i = 0; i < cs.size(); ++i) {
            const bool wantCcw = depths[i] % 2 == 0;
            if ((signedArea(cs[i]) > 0) != wantCcw) std::reverse(cs[i].begin(), cs[i].end());
            oriented.push_back(cs[i]);
        }
    }
    // bevel: inset every contour vertex along its miter so the front/back caps shrink by `bevel`
    auto key = [](const Vector2& p) { return std::make_pair(int64_t(std::llround(double(p.x) * 1e4)), int64_t(std::llround(double(p.y) * 1e4))); };
    std::map<std::pair<int64_t, int64_t>, Vector2> inset;
    if (bevel > 0.0f) {
        for (const Contour& c : oriented) {
            const size_t n = c.size();
            for (size_t i = 0; i < n; ++i) {
                const Vector2 dp = c[i] - c[(i + n - 1) % n], dn = c[(i + 1) % n] - c[i];
                Vector2 np(dp.y, -dp.x), nn(dn.y, -dn.x);
                if (np.length() > 1e-12f) np = np / np.length();
                if (nn.length() > 1e-12f) nn = nn / nn.length();
                Vector2 m = np + nn;
                const float ml = m.length();
                m = ml > 1e-9f ? m / ml : nn;
                const float k = bevel / std::max(0.5f, m.x * nn.x + m.y * nn.y); // miter, limited to 2x
                inset[key(c[i])] = c[i] - m * k;
            }
        }
    }
    auto capPos = [&](const Vector2& p) {
        const auto it = inset.find(key(p));
        return it == inset.end() ? p : it->second;
    };
    // caps: one vertex per triangulation point per side
    std::vector<uint32_t> front(tri.points.size()), back(tri.points.size());
    for (size_t i = 0; i < tri.points.size(); ++i) {
        const Vector2 p = capPos(tri.points[i]) + shift;
        front[i] = addVertex(Vector3(p.x, p.y, zf), Vector3(0, 0, 1), p);
        back[i] = addVertex(Vector3(p.x, p.y, zb), Vector3(0, 0, -1), p);
    }
    for (size_t i = 0; i + 2 < tri.indices.size(); i += 3) {
        addTri(front[tri.indices[i]], front[tri.indices[i + 1]], front[tri.indices[i + 2]]);
        addTri(back[tri.indices[i]], back[tri.indices[i + 2]], back[tri.indices[i + 1]]);
    }

    const float cosSmooth = std::cos(o.smoothAngleDeg * 3.14159265f / 180.0f);
    for (const Contour& c : oriented) {
        const size_t n = c.size();
        std::vector<Vector2> en(n); // outward normal of edge i -> i+1
        for (size_t i = 0; i < n; ++i) {
            const Vector2 d = c[(i + 1) % n] - c[i];
            Vector2 nn(d.y, -d.x);
            const float len = nn.length();
            en[i] = len > 1e-12f ? nn / len : Vector2(0, 0);
        }
        float run = 0.0f;
        for (size_t i = 0; i < n; ++i) {
            const Vector2 a = c[i] + shift, b = c[(i + 1) % n] + shift;
            const Vector2& prev = en[(i + n - 1) % n];
            const Vector2& cur = en[i];
            const Vector2& next = en[(i + 1) % n];
            auto smooth = [&](const Vector2& other) {
                if (cur.x * other.x + cur.y * other.y < cosSmooth) return cur;
                Vector2 s = cur + other;
                const float l = s.length();
                return l > 1e-9f ? s / l : cur;
            };
            const Vector2 na = smooth(prev), nb = smooth(next);
            const float len = (b - a).length();
            if (bevel <= 0.0f) {
                const uint32_t af = addVertex(Vector3(a.x, a.y, zf), Vector3(na.x, na.y, 0), Vector2(run, zf));
                const uint32_t ab = addVertex(Vector3(a.x, a.y, zb), Vector3(na.x, na.y, 0), Vector2(run, zb));
                const uint32_t bb = addVertex(Vector3(b.x, b.y, zb), Vector3(nb.x, nb.y, 0), Vector2(run + len, zb));
                const uint32_t bf = addVertex(Vector3(b.x, b.y, zf), Vector3(nb.x, nb.y, 0), Vector2(run + len, zf));
                addTri(af, ab, bb);
                addTri(af, bb, bf);
            } else {
                // rings, front to back: inset @ zf, edge @ zf-bevel, edge @ zb+bevel, inset @ zb
                const Vector2 ai = capPos(c[i]) + shift, bi = capPos(c[(i + 1) % n]) + shift;
                const float zA = zf - bevel, zB = zb + bevel, inv = 0.70710678f;
                auto nrm = [&](const Vector2& w, float z) { return Vector3(w.x * inv, w.y * inv, z * inv); };
                auto band = [&](const Vector2& p0, float z0, const Vector3& n0a, const Vector2& p1, float z1, const Vector3& n1a,
                                const Vector2& q0, float w0, const Vector3& n0b, const Vector2& q1, float w1, const Vector3& n1b) {
                    const uint32_t v00 = addVertex(Vector3(p0.x, p0.y, z0), n0a, Vector2(run, z0));
                    const uint32_t v10 = addVertex(Vector3(p1.x, p1.y, z1), n1a, Vector2(run + len, z1));
                    const uint32_t v11 = addVertex(Vector3(q1.x, q1.y, w1), n1b, Vector2(run + len, w1));
                    const uint32_t v01 = addVertex(Vector3(q0.x, q0.y, w0), n0b, Vector2(run, w0));
                    addTri(v00, v01, v11);
                    addTri(v00, v11, v10);
                };
                band(ai, zf, nrm(na, 1.0f), bi, zf, nrm(nb, 1.0f), a, zA, nrm(na, 1.0f), b, zA, nrm(nb, 1.0f));      // front chamfer
                band(a, zA, Vector3(na.x, na.y, 0), b, zA, Vector3(nb.x, nb.y, 0), a, zB, Vector3(na.x, na.y, 0), b, zB, Vector3(nb.x, nb.y, 0)); // wall
                band(a, zB, nrm(na, -1.0f), b, zB, nrm(nb, -1.0f), ai, zb, nrm(na, -1.0f), bi, zb, nrm(nb, -1.0f)); // back chamfer
            }
            run += len;
        }
    }
    return r;
}

MeshResult textToMesh(const QString& text, const QString& family, float size, const ExtrudeOptions& options)
{
    const Outlines o = outlinesFromText(text, family, size);
    if (!o.ok()) { MeshResult r; r.error = o.error.isEmpty() ? QStringLiteral("no outlines") : o.error; return r; }
    return extrude(o.contours, options);
}

bool bendAlongPath(EditableSubMesh& mesh, const std::vector<Vector3>& pathIn, float startOffset, QString* error)
{
    std::vector<Vector3> path;
    for (const Vector3& p : pathIn)
        if (path.empty() || (p - path.back()).squaredLength() > 1e-12f) path.push_back(p);
    if (path.size() < 2) { if (error) *error = QStringLiteral("the path needs at least 2 distinct points"); return false; }
    std::vector<float> arc(path.size(), 0.0f);
    for (size_t i = 1; i < path.size(); ++i) arc[i] = arc[i - 1] + (path[i] - path[i - 1]).length();
    struct Frame { Vector3 pos, t, up, front; };
    auto frameAt = [&](float s) {
        size_t seg;
        float u;
        if (s <= 0.0f) { seg = 0; u = s / (arc[1] - arc[0]); }
        else if (s >= arc.back()) { seg = path.size() - 2; u = 1.0f + (s - arc.back()) / (arc.back() - arc[path.size() - 2]); }
        else {
            seg = size_t(std::upper_bound(arc.begin(), arc.end(), s) - arc.begin()) - 1;
            seg = std::min(seg, path.size() - 2);
            u = (s - arc[seg]) / (arc[seg + 1] - arc[seg]);
        }
        Frame f;
        f.t = path[seg + 1] - path[seg];
        f.t.normalise();
        f.pos = path[seg] + (path[seg + 1] - path[seg]) * u;
        Vector3 up = Vector3::UNIT_Y - f.t * Vector3::UNIT_Y.dotProduct(f.t);
        if (up.squaredLength() < 1e-6f) up = Vector3::UNIT_Z - f.t * Vector3::UNIT_Z.dotProduct(f.t); // path runs vertically
        up.normalise();
        f.up = up;
        f.front = f.t.crossProduct(f.up);
        return f;
    };
    for (EditableVertex& v : mesh.vertices) {
        const Frame f = frameAt(v.position.x + startOffset);
        const Vector3 p = v.position, n = v.normal;
        v.position = f.pos + f.up * p.y + f.front * p.z;
        v.normal = f.t * n.x + f.up * n.y + f.front * n.z;
        v.normal.normalise();
    }
    return true;
}

} // namespace TextMesh
