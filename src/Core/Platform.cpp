#include "Platform.h"
#include <QAction>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

namespace QtMesh {
bool Workspaces::add(const Workspace &workspace, QAction *command)
{
    if (!command || workspace.id.isEmpty()) return false;
    for (const auto &entry : modules)
        if (entry.toMap().value("id") == workspace.id) return false;
    command->setText(workspace.title);
    command->setToolTip(workspace.hint);
    command->setCheckable(true);
    command->setObjectName("workspace" + workspace.id.left(1).toUpper() + workspace.id.mid(1));
    modules.append(QVariantMap{{"id", workspace.id}, {"entry", workspace.entry},
                               {"command", QVariant::fromValue(command)}});
    return true;
}

QString reference(const QString &document, const QString &file)
{
    return file.isEmpty() ? QString() : QFileInfo(document).absoluteDir().relativeFilePath(file);
}

QString resolve(const QString &document, const QString &path)
{
    return path.isEmpty() ? QString() : QDir::cleanPath(QFileInfo(document).absoluteDir().absoluteFilePath(path));
}

QString executable(const QString &name)
{
    auto path = QStandardPaths::findExecutable(name);
    if (!path.isEmpty()) return path;
    QStringList paths{QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/studio/tools/bin"};
#ifdef Q_OS_MACOS
    paths << QDir::homePath() + "/Library/Application Support/QtMeshEditor/QtMeshEditor/studio/tools/bin"
          << "/opt/homebrew/bin" << "/usr/local/bin";
#endif
    return QStandardPaths::findExecutable(name, paths);
}

bool Providers::add(const Provider &provider, Operation operation)
{
    if (provider.id.isEmpty() || !operation || entries.contains(provider.id)) return false;
    entries.insert(provider.id, {provider, std::move(operation)});
    return true;
}

QList<Provider> Providers::list() const
{
    QList<Provider> result;
    for (const auto &entry : entries) result.append(entry.provider);
    return result;
}

QString Providers::select(Media input, Media output, const QString &preferred) const
{
    for (const auto &entry : entries) {
        const auto &p = entry.provider;
        if (p.input == input && p.output == output && (preferred.isEmpty() || preferred == p.id))
            return p.id;
    }
    return {};
}

QString Providers::execute(const QString &id, Media input, Media output, const QJsonObject &options,
                           const QString &destination, const Execution &execution) const
{
    const auto it = entries.constFind(id);
    if (it == entries.cend() || it->provider.input != input || it->provider.output != output)
        return "Incompatible provider " + id;
    if (execution.cancelled()) return "Cancelled";
    return it->operation(options, destination, execution);
}
}
