#ifndef WRAPCONTROLLER_H
#define WRAPCONTROLLER_H

#include <QObject>
#include <QQmlEngine>
#include <QStringList>
#include <atomic>

/** Object-mode "Wrap to target" (#849): wraps the single selected mesh onto another scene mesh,
 *  keeping topology/UVs/skin weights. The fit runs on a worker thread; the result is applied on the
 *  main thread as one undo step. */
class WrapController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
    Q_PROPERTY(QStringList targetCandidates READ targetCandidates NOTIFY selectionChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(int progress READ progress NOTIFY busyChanged)
    Q_PROPERTY(int total READ total NOTIFY busyChanged)
public:
    static WrapController* instance();
    static WrapController* qmlInstance(QQmlEngine* engine, QJSEngine* scriptEngine);
    static void kill();

    bool hasSelection() const;
    QStringList targetCandidates() const;
    bool busy() const { return m_busy; }
    int progress() const { return m_progress; }
    int total() const { return m_total; }

    Q_INVOKABLE void wrapSelected(const QString& targetEntity, int stiffnessSteps, bool rigidAlign);
    Q_INVOKABLE void cancel();

signals:
    void selectionChanged();
    void busyChanged();
    void wrapFinished(const QString& status, bool isError);

private:
    WrapController();
    static WrapController* m_pSingleton;
    bool m_busy = false;
    int m_progress = 0, m_total = 0;
    std::atomic<bool> m_cancel{false};
};
#endif
