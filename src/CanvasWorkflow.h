#pragma once
#include <functional>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QUndoStack>
#include <QVariantList>

class CanvasWorkflow : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList nodes READ nodes NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool cancelling READ cancelling NOTIFY changed)
  public:
    explicit CanvasWorkflow(QObject *parent = nullptr, QString executable = {},
                            bool generatorAvailable = true, QString artifactDirectory = {});
    ~CanvasWorkflow() override;
    enum class ArtifactType { Image, Mesh, Material, Skeleton, Animation, File, Scene, Video };
    Q_ENUM(ArtifactType)
    QVariantList nodes() const { return graph.toVariantList(); }
    bool busy() const { return running; }
    bool cancelling() const { return running && cancelled; }
    std::function<bool(const QString&)> confirmMeshyUpload;
    std::function<bool(const QString& upload, bool personal, const QString& source)> confirmRodinUpload;
    Q_PROPERTY(QVariantList operationList READ operations NOTIFY providersChanged)
    Q_INVOKABLE QVariantList operations() const;
    Q_INVOKABLE QVariantList cards() const;
    Q_INVOKABLE QString thumbnail(QString id) const;
    Q_INVOKABLE QVariantMap artifact(QString id) const;
    Q_INVOKABLE QVariantList validate() const;
    Q_INVOKABLE QString add(QString op, double x, double y, QString source = {});
    Q_INVOKABLE bool changeMode(QString id, QString op);
    Q_INVOKABLE bool unlink(QString target, bool secondary = false);
    Q_INVOKABLE bool link(QString source, QString target, bool secondary = false);
    Q_INVOKABLE void edit(QString id, QString value);
    Q_INVOKABLE void move(QString id, double x, double y);
    Q_INVOKABLE void translate(QStringList ids, double dx, double dy);
    Q_INVOKABLE void autoLayout(double columnSpacing, double rowSpacing);
    Q_INVOKABLE void group(QStringList ids, bool together);
    Q_INVOKABLE void remove(QString id);
    Q_INVOKABLE void clear() { commit({}); }
    Q_INVOKABLE void undo() {
        if (!running)
            history.undo();
    }
    Q_INVOKABLE void redo() {
        if (!running)
            history.redo();
    }
    Q_INVOKABLE void run(QString id, bool force);
    Q_INVOKABLE void cancel();
    // Stage all changes on a copy. Approval commits one undo command.
    QString applyPlan(const QByteArray &json, bool approve);
    bool batch(const QString &sourceId, const QStringList &files);
    bool save(QString file, bool portableTemplate = false);
    bool hasUnsavedChanges() const { return persistentNodes() != savedNodes; }
    void newWorkflow();
    bool load(QString file);
  signals:
    void providersChanged();
    void changed();

  private:
    friend class CanvasEdit;
    QString executable;
    bool generatorAvailable;
    QString artifactDirectory;
    QJsonArray graph;
    QJsonArray savedNodes;
    QJsonArray persistentNodes(bool portableTemplate = false) const;
    QUndoStack history;
    QProcess *process = nullptr;
    QStringList queue;
    bool running = false;
    bool cancelled = false;
    int index(QString id) const;
    void commit(QJsonArray next);
    void advance();
};
