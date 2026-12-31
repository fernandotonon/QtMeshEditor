#include "CharacterAssets.h"

#include "../ModelFetch.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

namespace CharacterGen {
namespace CharacterAssets {

namespace {

constexpr const char* kBaseUrlSettingsKey = "ai/characterModelBaseUrl";
struct FileSpec { const char* name; const char* label; const char* sha256; bool optional = false; };   // optional: a failed download is not an error
constexpr const char* kMpfbBaseUrl = "https://github.com/fernandotonon/QtMeshEditor/releases/download/mpfb-assets-v1/";
constexpr FileSpec kMpfbFiles[] = {
    {"mpfb_body.qmcb", "MPFB body data (CC0)", "089e134bf777145205eb5a6a43ac96f9351a76abea396966370489a7e2522ee2"},
    {"mpfb_assets.qmcb", "MPFB skins, eyes, hair and clothes (CC0)", "9fc3b38d300df42e146ef2d4ace7c432e4d897ceae703ee47cf60edc17a71dab"},
    {"LICENSE-MPFB-data.txt", "MPFB data licence", "7086124f82523742a42b48e689963bb736e7d38ddc6ddd0d1b3e7f413eada1c7"},
};
}  // namespace

QString dir()
{
    const QString env = qEnvironmentVariable("QTMESH_CHARACTER_DIR");
    if (!env.isEmpty()) return env;
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/ai_models/character");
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
