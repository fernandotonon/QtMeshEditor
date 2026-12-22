#pragma once

#include <QAction>
#include <QBuffer>
#include <QIcon>
#include <QPixmap>
#include <QVariantList>

namespace EditorActions {
// Keep a live QAction for enablement, check state, shortcuts and dispatch.
// Only the icon is static. Some paint tools supply hand-drawn QIcons.
inline QVariantList model(const QList<QAction *> &actions, bool rail = false, bool images = true)
{
    QVariantList result;
    for (auto *action : actions) {
        const auto image = [action, images](QIcon::Mode mode) {
            // Popup menus never show the icon; rendering + PNG-encoding it per entry on every open made them slow.
            if (!images || action->icon().isNull()) return QString();
            QBuffer buffer;
            buffer.open(QIODevice::WriteOnly);
            action->icon().pixmap(48, 48, mode).save(&buffer, "PNG");
            return QStringLiteral("data:image/png;base64,") + buffer.data().toBase64();
        };
        result.append(QVariantMap{
            {"command", QVariant::fromValue(action)},
            {"image", image(QIcon::Normal)},
            {"disabledImage", rail ? image(QIcon::Disabled) : QString()},
            {"hasMenu", action->property("submenu").isValid()},
            {"submenu", action->property("submenu")},
            {"shortcut", action->shortcut().toString(QKeySequence::PortableText)},
            {"separator", action->isSeparator()}
        });
    }
    return result;
}
}

// A menu is a command tree. QML owns all presentation and popup lifetime.
class EditorMenu : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList entries READ entries NOTIFY entriesChanged)
public:
    explicit EditorMenu(QObject* parent) : EditorMenu({}, parent) {}
    EditorMenu(const QString& title, QObject* parent) : QObject(parent), m_title(title) {}
    const QList<QAction*>& actions() const { return m_actions; }
    QVariantList entries() const { return EditorActions::model(m_actions, false, false); }
    void clear() {
        const auto previous = m_actions;
        m_actions.clear();
        emit entriesChanged();
        for (auto* action : previous)
            if (action->parent() == this) action->deleteLater();
    }
    QAction* addAction(QAction* action) {
        m_actions.append(action);
        emit entriesChanged();
        return action;
    }
    QAction* addAction(const QString& text) { return addAction(new QAction(text, this)); }
    QAction* addAction(const QIcon& icon, const QString& text) {
        return addAction(new QAction(icon, text, this));
    }
    template<class Receiver, class Callback>
    QAction* addAction(const QString& text, Receiver* receiver, Callback callback) {
        auto* action = addAction(text);
        connect(action, &QAction::triggered, receiver, callback);
        return action;
    }
    QAction* addSeparator() {
        auto* action = new QAction(this);
        action->setSeparator(true);
        return addAction(action);
    }
    void removeAction(QAction* action) { m_actions.removeOne(action); emit entriesChanged(); }
    void insertAction(QAction* before, QAction* action) {
        m_actions.insert(m_actions.indexOf(before), action);
        emit entriesChanged();
    }
    void insertSeparator(QAction* before) {
        auto* action = new QAction(this);
        action->setSeparator(true);
        insertAction(before, action);
    }
    void insertMenu(QAction* before, EditorMenu* menu) {
        auto* action = new QAction(menu->m_title, this);
        attach(action, menu);
        insertAction(before, action);
    }
    static void attach(QAction* action, EditorMenu* menu) {
        action->setProperty("submenu", QVariant::fromValue(static_cast<QObject*>(menu)));
    }
    QAction* addMenu(EditorMenu* menu) {
        auto* action = new QAction(menu->m_title, this);
        attach(action, menu);
        return addAction(action);
    }
    EditorMenu* addMenu(const QString& title) {
        auto* menu = new EditorMenu(title, this);
        addMenu(menu);
        return menu;
    }
signals:
    void entriesChanged();
private:
    QString m_title;
    QList<QAction*> m_actions;
};
