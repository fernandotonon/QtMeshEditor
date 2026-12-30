#include "MhcloFit.h"

#include <QList>

#include <cmath>

namespace CharacterGen {
namespace Mhclo {

namespace {
void fail(QString* e, const QString& m) { if (e) *e = m; }
}

bool parse(const QByteArray& text, Asset& out, QString* error)
{
    out = Asset();
    bool inVerts = false, inDelete = false, sawVerts = false;
    std::vector<int32_t> pendingRange;
    const QList<QByteArray> lines = text.split('\n');
    for (QByteArray raw : lines) {
        const QString line = QString::fromUtf8(raw).trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
        const QStringList t = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        const QString key = t.first();
        if (key == QLatin1String("verts")) { inVerts = true; inDelete = false; sawVerts = true; continue; }
        if (key == QLatin1String("delete_verts")) { inDelete = true; inVerts = false; continue; }
        const bool numericLine = !t.isEmpty() && (t.first().at(0).isDigit() || t.first().at(0) == QLatin1Char('-'));
        if (inDelete && numericLine) {
            // "a - b" ranges and single vertices
            for (int i = 0; i < t.size(); ++i) {
                bool ok = false;
                const int a = t[i].toInt(&ok);
                if (!ok) { if (t[i] != QLatin1String("-")) { fail(error, QStringLiteral("bad delete_verts entry '%1'").arg(t[i])); return false; } continue; }
                if (i + 2 < t.size() && t[i + 1] == QLatin1String("-")) {
                    const int b = t[i + 2].toInt(&ok);
                    if (!ok || b < a) { fail(error, QStringLiteral("bad delete_verts range")); return false; }
                    for (int v = a; v <= b; ++v) out.deleteVerts.push_back(v);
                    i += 2;
                } else out.deleteVerts.push_back(a);
            }
            continue;
        }
        if (inVerts && numericLine) {
            Vertex v;
            bool ok = true;
            if (t.size() == 1) { v.v[0] = t[0].toInt(&ok); }
            else if (t.size() == 9) {
                for (int i = 0; i < 3; ++i) { v.v[size_t(i)] = t[i].toInt(&ok); if (!ok) break; }
                for (int i = 0; ok && i < 3; ++i) { v.w[size_t(i)] = t[3 + i].toFloat(&ok); }
                for (int i = 0; ok && i < 3; ++i) { v.offset[size_t(i)] = t[6 + i].toFloat(&ok); }
                v.count = 3;
            } else ok = false;
            if (!ok) { fail(error, QStringLiteral("bad vertex binding '%1'").arg(line)); return false; }
            out.verts.push_back(v);
            continue;
        }
        inDelete = false;   // (a key line may follow `verts 0`: the bindings continue after it)
        if (key == QLatin1String("obj_file") && t.size() > 1) out.objFile = t[1];
        else if (key == QLatin1String("material") && t.size() > 1) out.material = t[1];
        else if (key == QLatin1String("name") && t.size() > 1) out.name = t.mid(1).join(QLatin1Char(' '));
        else if ((key == QLatin1String("x_scale") || key == QLatin1String("y_scale") || key == QLatin1String("z_scale")) && t.size() == 4) {
            const size_t axis = key == QLatin1String("x_scale") ? 0 : key == QLatin1String("y_scale") ? 1 : 2;
            bool a = false, b = false, d = false;
            out.scaleVerts[axis] = {t[1].toInt(&a), t[2].toInt(&b)};
            out.scaleDen[axis] = t[3].toFloat(&d);
            if (!a || !b || !d || out.scaleDen[axis] == 0.0f) { fail(error, QStringLiteral("bad %1 line").arg(key)); return false; }
        }
    }
    if (!sawVerts || out.verts.empty()) { fail(error, QStringLiteral("the .mhclo has no vertex bindings")); return false; }
    return true;
}

bool parseObj(const QByteArray& text, ObjMesh& out, QString* error)
{
    out = ObjMesh();
    for (const QByteArray& raw : text.split('\n')) {
        const QByteArray line = raw.trimmed();
        if (line.startsWith("v ")) {
            const QList<QByteArray> t = line.split(' ');
            QList<QByteArray> n;
            for (const QByteArray& x : t) if (!x.isEmpty()) n << x;
            if (n.size() < 4) { fail(error, QStringLiteral("bad obj vertex")); return false; }
            for (int i = 1; i <= 3; ++i) out.positions.push_back(n[i].toFloat());
        } else if (line.startsWith("vt ")) {
            QList<QByteArray> n;
            for (const QByteArray& x : line.split(' ')) if (!x.isEmpty()) n << x;
            if (n.size() < 3) { fail(error, QStringLiteral("bad obj texcoord")); return false; }
            out.texcoords.push_back(n[1].toFloat());
            out.texcoords.push_back(n[2].toFloat());
        } else if (line.startsWith("f ")) {
            int size = 0;
            QList<QByteArray> n;
            for (const QByteArray& x : line.split(' ')) if (!x.isEmpty()) n << x;
            for (int i = 1; i < n.size(); ++i) {
                const QList<QByteArray> p = n[i].split('/');
                bool ok = false;
                const int v = p[0].toInt(&ok);
                if (!ok || v == 0) { fail(error, QStringLiteral("bad obj face")); return false; }
                int vt = -1;
                if (p.size() > 1 && !p[1].isEmpty()) vt = p[1].toInt() > 0 ? p[1].toInt() - 1 : -1;
                out.faceVertex.push_back(v - 1);
                out.faceUv.push_back(vt);
                ++size;
            }
            if (size < 3) { fail(error, QStringLiteral("an obj face has %1 corners").arg(size)); return false; }
            out.faceSize.push_back(size);
        }
    }
    const int nv = int(out.positions.size() / 3), nt = int(out.texcoords.size() / 2);
    for (int v : out.faceVertex) if (v < 0 || v >= nv) { fail(error, QStringLiteral("obj face vertex out of range")); return false; }
    for (int t : out.faceUv) if (t >= nt) { fail(error, QStringLiteral("obj face uv out of range")); return false; }
    return !out.positions.empty();
}

std::vector<float> fit(const Asset& a, const std::vector<float>& shaped)
{
    const size_t nv = shaped.size() / 3;
    std::array<float, 3> scale{1.0f, 1.0f, 1.0f};
    for (size_t ax = 0; ax < 3; ++ax) {
        const int32_t i = a.scaleVerts[ax][0], j = a.scaleVerts[ax][1];
        if (i < 0 || j < 0 || size_t(i) >= nv || size_t(j) >= nv) return {};
        scale[ax] = std::fabs(shaped[size_t(i) * 3 + ax] - shaped[size_t(j) * 3 + ax]) / a.scaleDen[ax];
    }
    std::vector<float> out(a.verts.size() * 3);
    for (size_t k = 0; k < a.verts.size(); ++k) {
        const Vertex& b = a.verts[k];
        for (int c = 0; c < b.count; ++c) if (b.v[size_t(c)] < 0 || size_t(b.v[size_t(c)]) >= nv) return {};
        for (size_t ax = 0; ax < 3; ++ax) {
            float p = 0.0f;
            for (int c = 0; c < b.count; ++c) p += b.w[size_t(c)] * shaped[size_t(b.v[size_t(c)]) * 3 + ax];
            out[k * 3 + ax] = p + b.offset[ax] * scale[ax];
        }
    }
    return out;
}

std::vector<float> fitDelta(const Asset& a, const std::vector<float>& d)
{
    const size_t nv = d.size() / 3;
    std::vector<float> out(a.verts.size() * 3, 0.0f);
    for (size_t k = 0; k < a.verts.size(); ++k) {
        const Vertex& b = a.verts[k];
        for (int c = 0; c < b.count; ++c) {
            if (b.v[size_t(c)] < 0 || size_t(b.v[size_t(c)]) >= nv) return {};
            for (size_t ax = 0; ax < 3; ++ax) out[k * 3 + ax] += b.w[size_t(c)] * d[size_t(b.v[size_t(c)]) * 3 + ax];
        }
    }
    return out;
}

}  // namespace Mhclo
}  // namespace CharacterGen
