#pragma once

#include <QObject>

class CloudUploadProgress : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool visible MEMBER m_visible NOTIFY changed)
    Q_PROPERTY(bool finished MEMBER m_finished NOTIFY changed)
    Q_PROPERTY(bool failed MEMBER m_failed NOTIFY changed)
    Q_PROPERTY(QString label MEMBER m_label NOTIFY changed)
    Q_PROPERTY(int current MEMBER m_current NOTIFY changed)
    Q_PROPERTY(int total MEMBER m_total NOTIFY changed)
public:
    using QObject::QObject;
    bool isHidden() const { return !m_visible; }
    void start(const QString& label, int total);
    void updateProgress(int current, int total, const QString& fileName);
    void finish(bool ok, const QString& message);
    void hideProgress();
    Q_INVOKABLE void cancel();

signals:
    void changed();
    void cancelRequested();

private:
    bool m_visible = false;
    bool m_finished = false;
    bool m_failed = false;
    QString m_label;
    int m_current = 0;
    int m_total = 1;
};
