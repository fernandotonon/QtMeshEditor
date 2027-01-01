#include "ScenePresets.h"
#include "AudioMix.h"
#include <QHash>
#include <QMap>
#include <algorithm>
#include <cmath>
#include <functional>

namespace QtMesh {
namespace {
QJsonArray rgb(double r, double g, double b) { return {r, g, b}; }

QJsonArray scaled(const QJsonArray &c, double s)
{
    return {c.at(0).toDouble() * s, c.at(1).toDouble() * s, c.at(2).toDouble() * s};
}

// Keys are merged by frame: a later key at the same frame replaces fields.
void addKeys(QJsonObject &object, const char *field, const QJsonArray &keys)
{
    QMap<int, QJsonObject> merged;
    for (const auto &v : object[field].toArray()) merged[v.toObject()["frame"].toInt()] = v.toObject();
    for (const auto &v : keys) {
        auto k = v.toObject();
        auto &slot = merged[k["frame"].toInt()];
        for (auto it = k.begin(); it != k.end(); ++it) slot[it.key()] = it.value();
    }
    QJsonArray out;
    for (const auto &k : merged) out.append(k);
    object[field] = out;
}

QJsonArray shifted(const QJsonArray &keys, int by)
{
    QJsonArray out;
    for (const auto &v : keys) {
        auto k = v.toObject();
        k["frame"] = std::max(0, k["frame"].toInt() + by);
        out.append(k);
    }
    return out;
}

struct Context {
    QHash<QString, int> objects, lights;
    QJsonArray objectList, lightList;
    QJsonObject groups;
    int rate = 24;

    QString resolve(const QJsonValue &targets, QStringList &objectIds, QStringList &lightIds) const
    {
        const auto list = targets.isString() ? QJsonArray{targets} : targets.toArray();
        if (list.isEmpty()) return "A track or preset needs targets";
        for (const auto &v : list) {
            const auto name = v.toString();
            if (name.startsWith('@')) {
                const auto group = groups[name.mid(1)];
                if (!group.isArray()) return "Unknown group " + name;
                if (auto e = resolve(group, objectIds, lightIds); !e.isEmpty()) return e;
            } else if (name.startsWith("light:")) {
                if (!lights.contains(name.mid(6))) return "Unknown light " + name.mid(6);
                lightIds << name.mid(6);
            } else {
                if (!objects.contains(name)) return "Unknown target " + name;
                objectIds << name;
            }
        }
        return {};
    }
};

// Seeded on/off switching between `from` and `from+frames`, ending "on" or "off".
QJsonArray flickerKeys(const QJsonObject &p, int from, int frames, const QJsonArray &on, const QJsonArray &off,
                       const char *field, bool endOn, std::uint32_t seed)
{
    QJsonArray keys;
    int f = from;
    std::uint32_t i = 0;
    bool lit = true;
    const double rate = std::clamp(p["rate"].toDouble(9), 1.0, 30.0); // switches per second
    while (f < from + frames) {
        keys.append(QJsonObject{{"frame", f}, {field, lit ? on : off}, {"step", true}});
        const double u = (Audio::jitter(seed, i++, 17) + 1) / 2;
        f += std::max(1, int(std::lround((0.3 + 1.4 * u) * 24.0 / rate)));
        lit = !lit;
    }
    keys.append(QJsonObject{{"frame", from + frames}, {field, endOn ? on : off}, {"step", true}});
    return keys;
}
}

QStringList presetTypes()
{
    return {"flicker", "powerDown", "powerUp", "activate", "pulse"};
}

QString expandScene(const QJsonObject &scene, QJsonObject &out)
{
    out = scene;
    if (!scene.contains("groups") && !scene.contains("tracks") && !scene.contains("presets")) return {};
    Context c;
    c.rate = scene["fps"].toInt(24);
    c.objectList = scene["objects"].toArray();
    c.lightList = scene["lightTracks"].toArray();
    c.groups = scene["groups"].toObject();
    for (int i = 0; i < c.objectList.size(); ++i) c.objects[c.objectList[i].toObject()["id"].toString()] = i;
    for (int i = 0; i < c.lightList.size(); ++i) {
        const auto id = c.lightList[i].toObject()["id"].toString();
        if (!id.isEmpty()) c.lights[id] = i;
    }
    for (auto it = c.groups.begin(); it != c.groups.end(); ++it)
        if (!it.value().isArray()) return "Group " + it.key() + " must list object IDs";
    auto object = [&](const QString &id) -> QJsonObject { return c.objectList[c.objects[id]].toObject(); };
    auto store = [&](const QString &id, const QJsonObject &o) { c.objectList[c.objects[id]] = o; };
    auto light = [&](const QString &id) -> QJsonObject { return c.lightList[c.lights[id]].toObject(); };
    auto storeLight = [&](const QString &id, const QJsonObject &o) { c.lightList[c.lights[id]] = o; };

    for (const auto &entry : scene["tracks"].toArray()) {
        const auto t = entry.toObject();
        QStringList ids, lamps;
        if (auto e = c.resolve(t["targets"], ids, lamps); !e.isEmpty()) return e;
        const int stagger = int(std::lround(t["stagger"].toDouble() * c.rate));
        for (int n = 0; n < ids.size(); ++n) {
            auto o = object(ids[n]);
            for (const char *field : {"materialKeys", "visibility", "speedKeys", "lookAt"})
                if (t.contains(field)) addKeys(o, field, shifted(t[field].toArray(), n * stagger));
            store(ids[n], o);
        }
        for (int n = 0; n < lamps.size(); ++n) {
            auto l = light(lamps[n]);
            if (t.contains("lightKeys")) addKeys(l, "keys", shifted(t["lightKeys"].toArray(), n * stagger));
            storeLight(lamps[n], l);
        }
    }

    for (const auto &entry : scene["presets"].toArray()) {
        const auto p = entry.toObject();
        const auto type = p["type"].toString();
        if (!presetTypes().contains(type)) return "Unknown preset " + type;
        QStringList ids, lamps;
        if (auto e = c.resolve(p["targets"], ids, lamps); !e.isEmpty()) return type + ": " + e;
        const int frame = p["frame"].toInt(-1);
        if (frame < 0) return type + ": a preset needs a start frame";
        const int frames = std::max(1, int(std::lround(p["duration"].toDouble(1.0) * c.rate)));
        const int stagger = int(std::lround(p["stagger"].toDouble() * c.rate));
        const auto seed = std::uint32_t(p["seed"].toInt(1));
        auto color = p["color"].toArray();
        if (color.size() != 3) color = rgb(1, 1, 1);
        const double power = p["emission"].toDouble(1.0);
        const auto lit = scaled(color, power), dark = rgb(0, 0, 0);
        // The start values come from the preset when set, else from "on".
        auto from = p["from"].toArray();
        if (from.size() != 3) from = lit;
        for (int n = 0; n < ids.size() + lamps.size(); ++n) {
            const bool isLight = n >= ids.size();
            const QString id = isLight ? lamps[n - ids.size()] : ids[n];
            const int at = frame + n * stagger;
            const char *field = isLight ? "color" : "emission";
            QJsonArray keys;
            if (isLight) {
                // Lights keep their direction/position: copy them from the nearest existing key.
                const auto existing = light(id)["keys"].toArray();
                if (existing.isEmpty()) return type + ": light " + id + " needs a key";
            }
            QJsonArray onColor = isLight ? (p["color"].isArray() ? scaled(color, power) : QJsonArray{}) : lit;
            if (isLight && onColor.isEmpty()) {
                const auto existing = light(id)["keys"].toArray();
                onColor = existing.first().toObject()["color"].toArray();
            }
            const auto startColor = isLight ? onColor : from;
            if (type == "flicker") {
                keys = flickerKeys(p, at, frames, startColor, dark, field, p["end"].toString("off") == "on",
                                   seed + std::uint32_t(n) * 7919u);
            } else if (type == "powerDown") {
                keys = QJsonArray{QJsonObject{{"frame", at}, {field, startColor}},
                                  QJsonObject{{"frame", at + frames}, {field, dark}}};
                if (!isLight && p["freeze"].toBool(true)) {
                    auto o = object(id);
                    addKeys(o, "speedKeys", QJsonArray{QJsonObject{{"frame", at}, {"speed", o.value("speed").toDouble(1)}},
                                                       QJsonObject{{"frame", at + frames}, {"speed", 0.0}}});
                    store(id, o);
                }
            } else if (type == "powerUp" || type == "activate") {
                const bool flash = type == "activate";
                keys = QJsonArray{QJsonObject{{"frame", at}, {field, dark}}};
                if (flash) keys.append(QJsonObject{{"frame", at + std::max(1, frames / 3)}, {field, scaled(onColor, 1.8)}});
                keys.append(QJsonObject{{"frame", at + frames}, {field, onColor}});
                if (!isLight && type == "powerUp" && p["resume"].toBool(true)) {
                    auto o = object(id);
                    addKeys(o, "speedKeys", QJsonArray{QJsonObject{{"frame", at}, {"speed", 0.0}},
                                                       QJsonObject{{"frame", at + frames}, {"speed", o.value("speed").toDouble(1)}}});
                    store(id, o);
                }
            } else if (type == "pulse") {
                const int period = std::max(2, int(std::lround(p["period"].toDouble(1.0) * c.rate)));
                const double low = std::clamp(p["low"].toDouble(0.15), 0.0, 1.0);
                for (int f = at; f <= at + frames; f += period / 2)
                    keys.append(QJsonObject{{"frame", f}, {field, ((f - at) / (period / 2)) % 2 ? scaled(onColor, low) : onColor}});
            }
            if (isLight) {
                // Rebuild full light keys: each needs direction/position as well as colour.
                auto l = light(id);
                const auto base = l["keys"].toArray();
                QJsonArray full;
                for (const auto &v : keys) {
                    auto k = v.toObject();
                    QJsonObject nearest = base.first().toObject();
                    for (const auto &b : base)
                        if (b.toObject()["frame"].toInt() <= k["frame"].toInt()) nearest = b.toObject();
                    for (auto it = nearest.begin(); it != nearest.end(); ++it)
                        if (!k.contains(it.key())) k[it.key()] = it.value();
                    full.append(k);
                }
                addKeys(l, "keys", full);
                storeLight(id, l);
            } else {
                auto o = object(id);
                addKeys(o, "materialKeys", keys);
                store(id, o);
            }
        }
    }
    out["objects"] = c.objectList;
    if (!c.lightList.isEmpty()) out["lightTracks"] = c.lightList;
    out.remove("tracks");
    out.remove("presets");
    out.remove("groups");
    return {};
}

namespace {
// Bracketing keys for a frame; returns false when there are none.
bool bracket(const QJsonArray &keys, double frame, QJsonObject &a, QJsonObject &b, double &u)
{
    if (keys.isEmpty()) return false;
    a = b = keys.first().toObject();
    for (const auto &v : keys) {
        b = v.toObject();
        if (b["frame"].toDouble() >= frame) break;
        a = b;
    }
    if (frame >= b["frame"].toDouble()) a = b;
    const double fa = a["frame"].toDouble(), fb = b["frame"].toDouble();
    u = fb > fa ? std::clamp((frame - fa) / (fb - fa), 0.0, 1.0) : 0.0;
    if (b["step"].toBool() && frame < fb) u = 0;
    return true;
}
}

bool sampleKeyedVector(const QJsonArray &keys, const char *field, double frame, double out[3])
{
    // Only keys carrying the field take part, so colour and emission keys can interleave.
    QJsonArray own;
    for (const auto &v : keys) if (v.toObject()[field].toArray().size() == 3) own.append(v);
    QJsonObject a, b;
    double u;
    if (!bracket(own, frame, a, b, u)) return false;
    for (int i = 0; i < 3; ++i) {
        const double x = a[field].toArray().at(i).toDouble(), y = b[field].toArray().at(i).toDouble();
        out[i] = x + (y - x) * u;
    }
    return true;
}

double sampleKeyedScalar(const QJsonArray &keys, const char *field, double frame, double fallback)
{
    QJsonArray own;
    for (const auto &v : keys) if (v.toObject()[field].isDouble()) own.append(v);
    QJsonObject a, b;
    double u;
    if (!bracket(own, frame, a, b, u)) return fallback;
    const double x = a[field].toDouble(), y = b[field].toDouble();
    return x + (y - x) * u;
}

bool sampleVisibility(const QJsonArray &keys, double frame, bool fallback)
{
    bool visible = fallback;
    for (const auto &v : keys) {
        const auto k = v.toObject();
        if (k["frame"].toDouble() > frame) break;
        visible = k["visible"].toBool(true);
    }
    return visible;
}

double integratedSpeed(const QJsonArray &keys, double baseSpeed, double frame, int rate)
{
    // Area under the speed curve from 0 to `frame`, in seconds of clip time.
    if (keys.isEmpty()) return baseSpeed * frame / rate;
    double area = 0, f0 = 0, s0 = keys.first().toObject()["speed"].toDouble(baseSpeed);
    for (const auto &v : keys) {
        const auto k = v.toObject();
        const double f1 = k["frame"].toDouble(), s1 = k["speed"].toDouble(baseSpeed);
        if (f1 >= frame) {
            const double u = f1 > f0 ? (frame - f0) / (f1 - f0) : 1;
            const double sf = s0 + (s1 - s0) * u;
            return (area + (frame - f0) * (s0 + sf) / 2) / rate;
        }
        area += (f1 - f0) * (s0 + s1) / 2;
        f0 = f1;
        s0 = s1;
    }
    return (area + (frame - f0) * s0) / rate;
}
}
