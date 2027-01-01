#include "MpfbController.h"
#include "EditorDialogs.h"
#include <QColor>
#include <QHash>

#include "CharacterAssets.h"
#include "HairTint.h"
#include "MpfbCLI.h"
#include "../Manager.h"
#include "../SelectionSet.h"
#include "../SentryReporter.h"
#include "../UndoManager.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QUndoCommand>
#include <QVariantList>

#include <OgreSceneNode.h>

#include <functional>
#include <mutex>

namespace CharacterGen {
namespace Mpfb {

namespace {

std::mutex g_mutex;
std::shared_ptr<const Data> g_data;
std::shared_ptr<const AssetPack> g_pack;
QString g_dataKey, g_packKey;

QString keyOf(const QString& path)
{
    const QFileInfo fi(path);
    return fi.absoluteFilePath() + QLatin1Char('|') + QString::number(fi.size()) + QLatin1Char('|') + QString::number(fi.lastModified().toSecsSinceEpoch());
}

bool ensureFiles(QString* error)
{
    if (!qEnvironmentVariableIsEmpty("QTMESH_MPFB_BUNDLE") || !qEnvironmentVariableIsEmpty("QTMESH_MPFB_ASSETS")) return true;   // the user's own build
    return CharacterAssets::ensureMpfbBlocking(error);   // verifies the pinned digests of the default hosting
}

}  // namespace

std::shared_ptr<const Data> sharedData(QString* error)
{
    if (!ensureFiles(error)) return nullptr;   // may download (nested event loop): never under the lock
    std::lock_guard<std::mutex> lock(g_mutex);
    const QString path = bundlePath();
    if (!QFileInfo::exists(path)) { if (error) *error = QStringLiteral("The MPFB data bundle %1 does not exist.").arg(path); return nullptr; }
    if (g_data && g_dataKey == keyOf(path)) return g_data;
    auto d = std::make_shared<Data>();
    if (!loadDataFromFile(path, *d, error)) return nullptr;
    g_data = d;
    g_dataKey = keyOf(path);
    return g_data;
}

std::shared_ptr<const AssetPack> sharedPack(QString* error)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    const QString path = assetPackPath();
    if (!QFileInfo::exists(path)) { if (error) *error = QStringLiteral("The MPFB asset bundle %1 does not exist.").arg(path); return nullptr; }
    if (g_pack && g_packKey == keyOf(path)) return g_pack;
    auto p = std::make_shared<AssetPack>();
    if (!loadAssetPackFromFile(path, *p, error)) return nullptr;
    g_pack = p;
    g_packKey = keyOf(path);
    return g_pack;
}

bool paramsFromJson(const QJsonObject& a, const AssetPack* pack, const Data* data, Params& p, QString* error)
{
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    auto slider = [&](const char* key, float& target) {
        if (!a.contains(QLatin1String(key))) return true;
        const QJsonValue v = a.value(QLatin1String(key));
        if (!v.isDouble() || v.toDouble() < 0.0 || v.toDouble() > 1.0) return fail(QStringLiteral("'%1' must be a number between 0 and 1.").arg(QLatin1String(key)));
        target = float(v.toDouble());
        return true;
    };
    if (!slider("gender", p.macros.gender) || !slider("age", p.macros.age) || !slider("muscle", p.macros.muscle) || !slider("weight", p.macros.weight)
        || !slider("height", p.macros.height) || !slider("proportions", p.macros.proportions)) return false;
    if (a.contains(QStringLiteral("race"))) {
        const QJsonValue r = a.value(QStringLiteral("race"));
        static const QStringList names{"asian", "caucasian", "african"};
        if (r.isString() && names.contains(r.toString().toLower())) { p.macros.race = {0, 0, 0}; p.macros.race[size_t(names.indexOf(r.toString().toLower()))] = 1.0f; }
        else if (r.isArray() && r.toArray().size() == 3) { for (int i = 0; i < 3; ++i) p.macros.race[size_t(i)] = float(r.toArray().at(i).toDouble()); }
        else return fail(QStringLiteral("'race' must be asian, caucasian, african or three weights [asian, caucasian, african]."));
    }
    if (a.contains(QStringLiteral("race_weights"))) {
        const QJsonValue r = a.value(QStringLiteral("race_weights"));
        if (!r.isArray() || r.toArray().size() != 3) return fail(QStringLiteral("'race_weights' must be [asian, caucasian, african] (0..1 each)."));
        float sum = 0;
        for (int i = 0; i < 3; ++i) { p.macros.race[size_t(i)] = std::max(0.0f, float(r.toArray().at(i).toDouble())); sum += p.macros.race[size_t(i)]; }
        if (sum <= 0.0f) p.macros.race = {1.0f / 3, 1.0f / 3, 1.0f / 3}; else for (float& w : p.macros.race) w /= sum;
    }
    auto name = [&](const char* key, QString& target, const char* kind) {
        if (!a.contains(QLatin1String(key))) return true;
        const QJsonValue v = a.value(QLatin1String(key));
        if (!v.isString()) return fail(QStringLiteral("'%1' must be a string.").arg(QLatin1String(key)));
        target = v.toString();
        if (kind && pack && !target.isEmpty() && target != QLatin1String("none") && target != QLatin1String("auto") && !pack->index.value(QLatin1String(kind)).toObject().contains(target))
            return fail(QStringLiteral("Unknown %1 '%2' (available: %3).").arg(QLatin1String(kind), target, pack->names(QLatin1String(kind)).join(QStringLiteral(", "))));
        return true;
    };
    if (!name("eyes", p.eyeColour, nullptr) || !name("eyebrows", p.eyebrows, "eyebrows") || !name("eyelashes", p.eyelashes, "eyelashes")
        || !name("teeth", p.teeth, "teeth") || !name("tongue", p.tongue, "tongue") || !name("hair", p.hair, "hair") || !name("skin_texture", p.skinName, "skins"))
        return false;
    if (a.contains(QStringLiteral("clothes"))) {
        if (!a.value(QStringLiteral("clothes")).isArray()) return fail(QStringLiteral("'clothes' must be an array of names."));
        p.clothes.clear();
        for (const QJsonValue& c : a.value(QStringLiteral("clothes")).toArray()) {
            if (!c.isString()) return fail(QStringLiteral("'clothes' must be an array of names."));
            if (pack && !pack->index.value(QStringLiteral("clothes")).toObject().contains(c.toString()))
                return fail(QStringLiteral("Unknown clothes '%1' (available: %2).").arg(c.toString(), pack->names(QStringLiteral("clothes")).join(QStringLiteral(", "))));
            p.clothes << c.toString();
        }
    }
    if (pack && p.eyeColour != QLatin1String("none") && !p.eyeColour.isEmpty() && pack->file(QStringLiteral("eyes"), QStringLiteral("high-poly"), QStringLiteral("materials/%1_eye.png").arg(p.eyeColour)).isEmpty())
        return fail(QStringLiteral("Unknown eye colour '%1'.").arg(p.eyeColour));
    if (a.contains(QStringLiteral("skin"))) {
        const QJsonValue v = a.value(QStringLiteral("skin"));
        CharacterGen::Rgb c;
        if (!v.isString() || !CharacterGen::Mpfb::parseSkinColour(v.toString(), c)) return fail(QStringLiteral("'skin' must be #rrggbb or pale/light/tan/brown/dark."));
        p.skin = c;
        p.tintSkin = true;
    }
    if (a.contains(QStringLiteral("hair_colour"))) {
        const QJsonValue v = a.value(QStringLiteral("hair_colour"));
        CharacterGen::Rgb c;
        if (!v.isString() || !CharacterGen::parseHairColour(v.toString(), &c)) return fail(QStringLiteral("'hair_colour' must be a preset (black, dark_brown, brown, light_brown, blonde, platinum_blonde, red, gray, white) or #rrggbb."));
        p.hairColour = c;
        p.tintHair = true;
    }
    if (a.contains(QStringLiteral("expressions"))) p.expressions = a.value(QStringLiteral("expressions")).toBool(true);
    if (a.contains(QStringLiteral("facing_z"))) p.facePlusZ = a.value(QStringLiteral("facing_z")).toBool(false);
    if (a.contains(QStringLiteral("details"))) {
        if (!a.value(QStringLiteral("details")).isObject()) return fail(QStringLiteral("'details' must be an object {target: weight}."));
        const QJsonObject d = a.value(QStringLiteral("details")).toObject();
        for (auto it = d.begin(); it != d.end(); ++it) {
            if (!it.value().isDouble()) return fail(QStringLiteral("detail '%1' needs a number.").arg(it.key()));
            if (data && data->targetIndexOf(it.key()) < 0) return fail(QStringLiteral("Unknown target '%1'.").arg(it.key()));
            p.details.emplace_back(it.key(), float(it.value().toDouble()));
        }
    }
    return true;
}

}  // namespace Mpfb
}  // namespace CharacterGen

namespace {

/// Builds a character as a new node; undo removes it. With an old node: it is replaced (undo brings the old one back, rebuilt from its params).
class MpfbCharacterCommand : public QUndoCommand
{
public:
    struct Outcome { bool created = false; QString error, nodeName; };

    MpfbCharacterCommand(std::shared_ptr<const CharacterGen::Mpfb::Data> data, std::shared_ptr<const CharacterGen::Mpfb::AssetPack> pack,
                         CharacterGen::Mpfb::Params params, QString oldNode, CharacterGen::Mpfb::Params oldParams, std::shared_ptr<Outcome> out)
        : m_data(std::move(data)), m_pack(std::move(pack)), m_params(std::move(params)), m_oldNode(std::move(oldNode)),
          m_oldParams(std::move(oldParams)), m_out(std::move(out))
    {
        static int serial = 0;
        m_serial = ++serial;
        setText(QObject::tr("Generate character (MPFB)"));
    }

    void redo() override
    {
        if (m_created) return;
        if (!m_oldNode.isEmpty()) destroyNode(m_oldNode);
        const QString name = build(m_params);
        if (name.isEmpty()) { setObsolete(true); return; }
        m_node = name;
        m_created = true;
        m_out->created = true;
        m_out->nodeName = m_node;
    }

    void undo() override
    {
        if (!m_created) return;
        destroyNode(m_node);
        m_created = false;
        if (!m_oldNode.isEmpty()) {
            const QString restored = build(m_oldParams);
            if (!restored.isEmpty()) m_oldNode = restored;
        }
    }

private:
    static void destroyNode(const QString& name)
    {
        for (auto* n : Manager::getSingleton()->getSceneNodes())
            if (QString::fromStdString(n->getName()) == name) {
                SelectionSet::getSingleton()->clearList();
                Manager::getSingleton()->destroySceneNode(n);
                return;
            }
    }
    QString build(const CharacterGen::Mpfb::Params& p)
    {
        QString err;
        CharacterGen::Mpfb::BuildReport rep;
        Ogre::SceneNode* node = CharacterGen::Mpfb::createCharacterInScene(
            *m_data, p, QStringLiteral("mpfb_%1_%2").arg(m_serial).arg(++m_revision), &rep, &err, m_pack.get());
        if (!node) { m_out->error = err; return QString(); }
        SelectionSet::getSingleton()->selectOne(node);
        return QString::fromStdString(node->getName());
    }

    std::shared_ptr<const CharacterGen::Mpfb::Data> m_data;
    std::shared_ptr<const CharacterGen::Mpfb::AssetPack> m_pack;
    CharacterGen::Mpfb::Params m_params;
    QString m_oldNode;
    CharacterGen::Mpfb::Params m_oldParams;
    std::shared_ptr<Outcome> m_out;
    QString m_node;
    bool m_created = false;
    int m_serial = 0, m_revision = 0;
};

QStringList filtered(const QStringList& all, const std::function<bool(const QString&)>& keep)
{
    QStringList out;
    for (const QString& s : all) if (keep(s)) out << s;
    return out;
}

}  // namespace

MpfbController* MpfbController::s_instance = nullptr;

MpfbController* MpfbController::instance()
{
    if (!s_instance) s_instance = new MpfbController();
    return s_instance;
}

MpfbController* MpfbController::qmlInstance(QQmlEngine*, QJSEngine*)
{
    MpfbController* c = instance();
    QQmlEngine::setObjectOwnership(c, QQmlEngine::CppOwnership);
    return c;
}

void MpfbController::kill()
{
    delete s_instance;
    s_instance = nullptr;
}

bool MpfbController::dataPresent() const { return CharacterGen::CharacterAssets::mpfbPresent() || QFileInfo::exists(CharacterGen::Mpfb::bundlePath()); }

void MpfbController::setStatus(const QString& s, bool busy)
{
    m_status = s;
    m_busy = busy;
    emit statusChanged();
}

namespace {
// the names for the pickers come from the asset file when it is there (no download just to fill a combo box)
std::shared_ptr<const CharacterGen::Mpfb::AssetPack> peekPack()
{
    if (!QFileInfo::exists(CharacterGen::Mpfb::assetPackPath())) return nullptr;
    return CharacterGen::Mpfb::sharedPack(nullptr);
}
}  // namespace

QStringList MpfbController::hairNames() const { auto p = peekPack(); return p ? p->names(QStringLiteral("hair")) : QStringList(); }
QStringList MpfbController::eyebrowNames() const { auto p = peekPack(); return p ? p->names(QStringLiteral("eyebrows")) : QStringList(); }
QStringList MpfbController::skinNames() const { auto p = peekPack(); return p ? p->names(QStringLiteral("skins")) : QStringList(); }
QStringList MpfbController::eyeColours() const
{
    auto p = peekPack();
    QStringList out;
    if (!p) return out;
    for (const QJsonValue& v : p->index.value(QStringLiteral("eyes")).toObject().value(QStringLiteral("high-poly")).toArray())
        if (v.toString().startsWith(QLatin1String("materials/"))) out << v.toString().mid(10).remove(QStringLiteral("_eye.png"));
    return out;
}
QStringList MpfbController::outfits() const { auto p = peekPack(); return p ? filtered(p->names(QStringLiteral("clothes")), [](const QString& s) { return s.contains(QLatin1String("suit")); }) : QStringList(); }
QStringList MpfbController::shoes() const { auto p = peekPack(); return p ? filtered(p->names(QStringLiteral("clothes")), [](const QString& s) { return s.startsWith(QLatin1String("shoes")); }) : QStringList(); }
QStringList MpfbController::hats() const { auto p = peekPack(); return p ? filtered(p->names(QStringLiteral("clothes")), [](const QString& s) { return s.startsWith(QLatin1String("fedora")); }) : QStringList(); }

bool MpfbController::hasCharacter() const
{
    if (m_currentNode.isEmpty() || !Manager::getSingletonPtr()) return false;
    for (auto* n : Manager::getSingleton()->getSceneNodes())
        if (QString::fromStdString(n->getName()) == m_currentNode) return true;
    return false;
}

QString MpfbController::download()
{
    QString err;
    setStatus(tr("Downloading the character data…"), true);
    const bool ok = CharacterGen::CharacterAssets::ensureMpfbBlocking(&err);
    setStatus(ok ? tr("Character data ready.") : err, false);
    return ok ? QString() : err;
}

QString MpfbController::generate(const QVariantMap& settings, bool replace)
{
    if (m_busy) return QStringLiteral("busy");
    if (!Manager::getSingletonPtr()) return QStringLiteral("No active scene.");
    SentryReporter::addBreadcrumb(QStringLiteral("ui.action"), QStringLiteral("character.mpfb.generate"));
    QString err;
    setStatus(tr("Loading the character data…"), true);
    const auto data = CharacterGen::Mpfb::sharedData(&err);
    const auto pack = data ? CharacterGen::Mpfb::sharedPack(&err) : nullptr;
    if (!data || !pack) { setStatus(err, false); return err; }
    CharacterGen::Mpfb::Params p;
    if (!CharacterGen::Mpfb::paramsFromJson(QJsonObject::fromVariantMap(settings), pack.get(), data.get(), p, &err)) { setStatus(err, false); return err; }
    setStatus(tr("Building character…"), true);
    auto out = std::make_shared<MpfbCharacterCommand::Outcome>();
    const bool swap = replace && m_haveParams && hasCharacter();
    UndoManager::getSingleton()->push(new MpfbCharacterCommand(data, pack, p, swap ? m_currentNode : QString(), swap ? m_currentParams : CharacterGen::Mpfb::Params(), out));
    if (!out->created) {
        setStatus(out->error, false);
        return out->error.isEmpty() ? QStringLiteral("failed") : out->error;
    }
    m_currentNode = out->nodeName;
    m_currentParams = p;
    m_haveParams = true;
    setStatus(tr("Character ready (Ctrl+Z goes back)."), false);
    return {};
}

QString MpfbController::pickColour(const QString& initial) const
{
    const QColor c = EditorDialogs::color(QColor(initial), QStringLiteral("Colour"));
    return c.isValid() ? c.name() : QString();
}

QVariantList MpfbController::hairColourPresets() const
{
    QVariantList list;
    for (const CharacterGen::HairColourPreset& pr : CharacterGen::hairColourPresets())
        list.append(QVariantMap{{"name", pr.name}, {"label", pr.label}, {"colour", CharacterGen::hairColourHex(pr.colour)}});
    return list;
}

QString MpfbController::thumbnail(const QString& kind, const QString& name) const
{
    static QHash<QString, QString> cache;
    const QString key = kind + QLatin1Char('/') + name;
    const auto it = cache.constFind(key);
    if (it != cache.constEnd()) return it.value();
    QString url;
    if (auto p = peekPack()) {
        const QByteArray png = p->file(kind, name, QStringLiteral("thumb.thumb"));
        if (!png.isEmpty()) url = QStringLiteral("data:image/png;base64,") + QString::fromLatin1(png.toBase64());
    }
    if (!url.isEmpty()) cache.insert(key, url);
    return url;
}
