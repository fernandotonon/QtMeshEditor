#include "CharacterAssets.h"

#include "../ModelFetch.h"

#include "QmcBundle.h"

#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

namespace CharacterGen {
namespace CharacterAssets {

namespace {

constexpr const char* kBaseUrlSettingsKey = "ai/characterModelBaseUrl";
// Hosted on the character-assets-v1 GitHub release (pinned digests below). The
// HF models repo under character/ is the long-term mirror; until a write token
// re-uploads the body/head bundles there, GitHub is the default that first-use
// download can actually reach (HF currently only has the optional hair files).
constexpr const char* kDefaultBaseUrl =
    "https://github.com/fernandotonon/QtMeshEditor/releases/download/character-assets-v1/";

struct FileSpec { const char* name; const char* label; const char* sha256; bool optional = false; };   // optional: a failed download is not an error
constexpr const char* kMpfbBaseUrl = "https://github.com/fernandotonon/QtMeshEditor/releases/download/mpfb-assets-v1/";
constexpr FileSpec kMpfbFiles[] = {
    {"mpfb_body.qmcb", "MPFB body data (CC0)", "089e134bf777145205eb5a6a43ac96f9351a76abea396966370489a7e2522ee2"},
    {"mpfb_assets.qmcb", "MPFB skins, eyes, hair and clothes (CC0)", "fe3e37f22425f89206adfbbfe13048f1fffc31012bf31cbb3f0e4670d01364b5"},
    {"LICENSE-MPFB-data.txt", "MPFB data licence", "7086124f82523742a42b48e689963bb736e7d38ddc6ddd0d1b3e7f413eada1c7"},
};
constexpr FileSpec kFiles[] = {
    {"mhr_character.qmcb", "character body (MHR)", "58f3903e6e93026e18c9dbffdaf2634fa8815b919f93f6cf5e347425bacbec6c"},
    {"ict_character.qmcb", "character head (ICT-FaceKit)", "f1b74cebf2bc8e21276e7f1ce717b0c52122bb1def9cb214052364952ae657f1"},
    {"LICENSE-MHR.txt", "MHR licence", "cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30"},
    {"LICENSE-ICT-FaceKit.txt", "ICT-FaceKit licence", "b20a78d8fc51657e14f3e00c8abb538d786ad00aa63210328c22565e583167e1"},
    {"hair_character.qmcb", "character hairstyles (MakeHuman, CC0)", "69cbb5ec8fe23a13ed70313e6b9983b6df3e0d3abb5d71cb2e3fd7d8c693c716", true},
    {"LICENSE-MakeHuman-hair.txt", "hairstyles licence", "1397704a53d998016e743c3add6801160c2b615536eed3b0c7cfd0911f3e38eb", true},
};

}  // namespace

QString dir()
{
    const QString env = qEnvironmentVariable("QTMESH_CHARACTER_DIR");
    if (!env.isEmpty()) return env;
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/ai_models/character");
}

bool present()
{
    return QFileInfo::exists(QDir(dir()).filePath(QStringLiteral("mhr_character.qmcb")))
           && QFileInfo::exists(QDir(dir()).filePath(QStringLiteral("ict_character.qmcb")));
}

QStringList hairStyleNames(const QString& folder)
{
    static QString cachedPath;
    static QDateTime cachedTime;
    static QStringList cachedNames;
    const QFileInfo info(QDir(folder.isEmpty() ? dir() : folder).filePath(QStringLiteral("hair_character.qmcb")));
    if (!info.exists()) return QStringList();
    if (info.absoluteFilePath() == cachedPath && info.lastModified() == cachedTime) return cachedNames;
    QStringList names;
    QmcBundle bundle;
    if (bundle.open(info.absoluteFilePath())) {
        const QJsonArray styles = QJsonDocument::fromJson(bundle.readBytes(QStringLiteral("meta"))).object().value(QStringLiteral("styles")).toArray();
        for (const QJsonValue& s : styles) names << s.toObject().value(QStringLiteral("name")).toString();
    }
    cachedPath = info.absoluteFilePath();
    cachedTime = info.lastModified();
    cachedNames = names;
    return names;
}

namespace {
bool ensureFiles(const FileSpec* files, size_t count, const char* defaultBase, QString* error)
{
    QString base = QSettings().value(QString::fromLatin1(kBaseUrlSettingsKey)).toString();
    if (base.isEmpty()) {
        const QByteArray env = qgetenv("QTMESH_CHARACTER_MODEL_BASE_URL");
        base = env.isEmpty() ? QString::fromLatin1(defaultBase) : QString::fromUtf8(env);
    }
    const bool defaultHosting = base == QString::fromLatin1(defaultBase);
    if (!base.endsWith(QLatin1Char('/'))) base += QLatin1Char('/');
    const bool noDownload = !qEnvironmentVariableIsEmpty("QTMESH_CHARACTER_NO_DOWNLOAD");
    // a user-chosen directory (QTMESH_CHARACTER_DIR) holds the user's own build: it is used as it is
    const bool ownDir = !qEnvironmentVariable("QTMESH_CHARACTER_DIR").isEmpty();

    QDir().mkpath(dir());
    for (size_t fi = 0; fi < count; ++fi) {
        const FileSpec& f = files[fi];
        const QString dest = QDir(dir()).filePath(QString::fromLatin1(f.name));
        const bool licence = QString::fromLatin1(f.name).startsWith(QLatin1String("LICENSE"));
        if (f.optional && noDownload) continue;
        if (QFileInfo::exists(dest) && (ownDir || !defaultHosting)) continue;
        if (noDownload && !QFileInfo::exists(dest)) {
            if (licence) continue;   // the licence texts are a courtesy copy, not needed to run
            if (error) *error = QStringLiteral("%1 is missing and downloads are disabled by QTMESH_CHARACTER_NO_DOWNLOAD")
                                    .arg(QString::fromLatin1(f.name));
            return false;
        }
        ModelFetch::Request req;
        req.url = noDownload ? QString() : base + QString::fromLatin1(f.name);
        req.destination = dest;
        req.label = QString::fromLatin1(f.label);
        req.timeoutMs = 600000;
        if (defaultHosting) req.expectedSha256 = QString::fromLatin1(f.sha256);
        const ModelFetch::Outcome fo = ModelFetch::ensureBlocking(req);
        if (!fo.ok && f.optional) continue;   // no hair picker, everything else works
        if (!fo.ok) {
            if (error) *error = fo.error;
            return false;
        }
    }
    return true;
}

}  // namespace

bool ensureBlocking(QString* error)
{
    return ensureFiles(kFiles, sizeof(kFiles) / sizeof(kFiles[0]), kDefaultBaseUrl, error);
}

bool ensureMpfbBlocking(QString* error)
{
    return ensureFiles(kMpfbFiles, sizeof(kMpfbFiles) / sizeof(kMpfbFiles[0]), kMpfbBaseUrl, error);
}

bool mpfbPresent()
{
    return QFileInfo::exists(QDir(dir()).filePath(QStringLiteral("mpfb_body.qmcb"))) && QFileInfo::exists(QDir(dir()).filePath(QStringLiteral("mpfb_assets.qmcb")));
}

}  // namespace CharacterAssets
}  // namespace CharacterGen
