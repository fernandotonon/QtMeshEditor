#pragma once

#include <QJsonObject>
#include <QMap>
#include <QUrl>
#include <QVariantList>
#include <functional>

class QAction;

namespace QtMesh {
struct Workspace {
    QString id, title, hint;
    QUrl entry;
};

// The shell owns the commands and retains each lazy view until shutdown.
class Workspaces {
public:
    bool add(const Workspace &workspace, QAction *command);
    QVariantList entries() const { return modules; }
private:
    QVariantList modules;
};

QString reference(const QString &document, const QString &file);
QString resolve(const QString &document, const QString &reference);
QString executable(const QString &name);

enum class Media { Image, Model, Clip, Text, Speech, Movie, Scene };
struct Provider {
    QString id, title;
    Media input, output;
    QStringList dependencies;
    QString hardware, license;
    QJsonObject parameters;
};
struct Execution {
    std::function<bool()> cancelled;
    std::function<void(const QString &)> progress;
    // Return an empty string on success or a diagnostic. Arguments never pass through a shell.
    std::function<QString(const QString &, const QStringList &)> run;
};
using Operation = std::function<QString(const QJsonObject &, const QString &, const Execution &)>;
class Providers {
public:
    bool add(const Provider &provider, Operation operation);
    QList<Provider> list() const;
    QString select(Media input, Media output, const QString &preferred = {}) const;
    QString execute(const QString &id, Media input, Media output, const QJsonObject &options,
                    const QString &destination, const Execution &execution) const;
private:
    struct Entry { Provider provider; Operation operation; };
    QMap<QString, Entry> entries;
};
}
