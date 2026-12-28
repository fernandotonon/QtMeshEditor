#ifndef VARIANTSCONTROLLER_H
#define VARIANTSCONTROLLER_H

#include <QObject>
#include <QQmlEngine>
#include <QString>
#include <atomic>

/** Object-mode "AI: Variations" (epic #845, Slice C #848): N variants of the selected mesh via the
 *  TripoSG VAE encoder + SDEdit flow. Runs on a worker thread; each variant is inserted into the scene
 *  (a sibling node in a row) on the main thread as soon as it finishes. */
class VariantsController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString progressLabel READ progressLabel NOTIFY busyChanged)
    Q_PROPERTY(double progressFraction READ progressFraction NOTIFY busyChanged)
    // Last completion message, kept here (not in the lazily-loaded QML) so it survives a collapsed section.
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)
    Q_PROPERTY(bool statusIsError READ statusIsError NOTIFY statusChanged)
public:
    static VariantsController* instance();
    static VariantsController* qmlInstance(QQmlEngine* engine, QJSEngine* scriptEngine);
    static void kill();

    bool hasSelection() const;
    bool available() const;
    bool busy() const { return m_busy; }
    QString progressLabel() const { return m_label; }
    double progressFraction() const { return m_fraction; }

    Q_INVOKABLE void generate(int count, double strength, int seed, int steps, int resolution, const QString& region = QString());
    // Slice G (#852): DetailGen3D detail enhancement of the selected mesh, conditioned on a front render.
    Q_INVOKABLE void enhance(int seed, int steps, int resolution);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clearStatus();
    QString statusText() const { return m_statusText; }
    bool statusIsError() const { return m_statusIsError; }

signals:
    void selectionChanged();
    void busyChanged();
    void finished(const QString& status, bool isError);
    void statusChanged();

private:
    VariantsController();
    static VariantsController* m_pSingleton;
    bool m_busy = false;
    QString m_statusText;
    bool m_statusIsError = false;
    QString m_label;
    double m_fraction = 0.0;
    std::atomic<bool> m_cancel{false};
};
#endif
