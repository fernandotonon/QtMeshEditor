#pragma once

#include <QColor>
#include <QGuiApplication>
#include <QPointer>
#include <QDir>
#include <QEventLoop>
#include <QQmlComponent>
#include <QQuickView>
#include <memory>

namespace EditorDialogs {

inline QPointer<QQuickView> editorWindow;

inline QWindow* parentWindow(QQuickView* editor)
{
    auto* focus = qobject_cast<QQuickWindow*>(QGuiApplication::focusWindow());
    // A menu may still own focus while its action is being dispatched.
    // It disappears as the action returns and cannot own a child dialog.
    return focus && focus->isVisible() && focus->type() != Qt::Popup ? focus : editor;
}

// Use the editor engine so dialogs share the theme, QML modules and models.
// Keep blocking calls only for workflows that need a result before continuing.
inline QQuickWindow* window(QQuickView* editor, const QString& source,
                            const QVariantMap& properties = {})
{
    if (!editor) editor = editorWindow;
    if (!editor) return nullptr;
    QQmlComponent component(editor->engine(), QUrl("qrc:/ModeBar/" + source + ".qml"));
    auto* dialog = qobject_cast<QQuickWindow*>(component.createWithInitialProperties(properties));
    if (!dialog) {
        QMessageLogger().critical() << component.errors();
        return nullptr;
    }
    dialog->setTransientParent(parentWindow(editor));
    dialog->QObject::setParent(editor);
    return dialog;
}

inline void open(QQuickView* editor, const QString& source, const QVariantMap& properties = {})
{
    if (auto* dialog = window(editor, source, properties)) {
        QObject::connect(dialog, &QWindow::visibleChanged, dialog, [dialog](bool visible) {
            if (!visible) dialog->deleteLater();
        });
        dialog->show();
    }
}

inline bool exec(QQuickWindow* dialog)
{
    if (!dialog) return false;
    QEventLoop loop;
    QObject::connect(dialog, &QWindow::visibleChanged, &loop, [&loop](bool visible) {
        if (!visible) loop.quit();
    });
    dialog->setModality(Qt::WindowModal);
    dialog->show();
    if (dialog->isVisible()) loop.exec();
    return dialog->property("choice").toInt() >= 0;
}

inline int choose(QQuickView* editor, const QString& title, const QString& message, const QStringList& buttons)
{
    std::unique_ptr<QQuickWindow> dialog(window(editor, "EditorPrompt",
        {{"title", title}, {"message", message}, {"buttons", buttons}}));
    return exec(dialog.get()) ? dialog->property("choice").toInt() : -1;
}

inline void notify(QQuickView* editor, const QString& title, const QString& message)
{
    open(editor, "EditorPrompt", {{"title", title}, {"message", message},
                                 {"buttons", QStringList{QObject::tr("OK")}}});
}

inline bool confirm(QQuickView* editor, const QString& title, const QString& message)
{
    return choose(editor, title, message, {QObject::tr("Yes"), QObject::tr("No")}) == 0;
}

inline void startupMessage(const QString& title, const QString& message)
{
    QQuickView host;
    choose(&host, title, message, {QObject::tr("OK")});
}

inline bool runPicker(QObject* picker)
{
    QEventLoop loop;
    QObject::connect(picker, SIGNAL(accepted()), &loop, SLOT(quit()));
    QObject::connect(picker, SIGNAL(rejected()), &loop, SLOT(quit()));
    QMetaObject::invokeMethod(picker, "open");
    if (picker->property("visible").toBool()) loop.exec();
    return picker->property("result").toInt() != 0;
}

inline QColor color(const QColor& initial, const QString& title, bool alpha = false)
{
    if (!editorWindow) return {};
    QQmlComponent component(editorWindow->engine(), QUrl("qrc:/ModeBar/EditorColor.qml"));
    std::unique_ptr<QObject> picker(component.createWithInitialProperties({
        {"parentWindow", QVariant::fromValue(parentWindow(editorWindow))},
        {"title", title}, {"selectedColor", initial}, {"alpha", alpha}}));
    if (!picker) {
        QMessageLogger().critical() << component.errors();
        return {};
    }
    return runPicker(picker.get()) ? picker->property("selectedColor").value<QColor>() : QColor();
}

enum class Selection { Open, Multiple, Save, Folder };

inline QStringList select(QQuickView* editor, Selection mode, const QString& title,
                          const QString& initial = {}, const QString& filters = {},
                          const QString& suffix = {}, QString* selectedFilter = nullptr)
{
    if (!editor) editor = editorWindow;
    if (!editor) return {};
    const bool folder = mode == Selection::Folder;
    QQmlComponent component(editor->engine(), QUrl(folder ? "qrc:/ModeBar/EditorFolder.qml"
                                                         : "qrc:/ModeBar/EditorFile.qml"));
    QVariantMap props{{"parentWindow", QVariant::fromValue(parentWindow(editor))},
                      {"title", title}};
    if (!initial.isEmpty()) {
        const QFileInfo info(initial);
        const auto dir = info.isDir() ? info.absoluteFilePath()
            : info.isAbsolute() ? info.absolutePath() : QDir::homePath();
        props.insert("currentFolder", QUrl::fromLocalFile(dir));
        if (!folder && !info.isDir())
            props.insert("selectedFile", QUrl::fromLocalFile(QDir(dir).filePath(info.fileName())));
    }
    if (!folder) {
        props.insert("multiple", mode == Selection::Multiple);
        props.insert("saving", mode == Selection::Save);
        QStringList names = filters.split(";;", Qt::SkipEmptyParts);
        if (selectedFilter && names.contains(*selectedFilter))
            props.insert("preferredFilter", names.indexOf(*selectedFilter));
        for (auto& name : names)
            if (name.startsWith("*.")) name = QObject::tr("Files (%1)").arg(name);
        props.insert("nameFilters", names);
        props.insert("defaultSuffix", suffix);
    }
    std::unique_ptr<QObject> picker(component.createWithInitialProperties(props));
    if (!picker) {
        QMessageLogger().critical() << component.errors();
        return {};
    }
    if (!runPicker(picker.get())) return {};
    if (selectedFilter) {
        const auto names = filters.split(";;", Qt::SkipEmptyParts);
        *selectedFilter = names.value(picker->property("filterIndex").toInt(), *selectedFilter);
    }
    if (folder) return {picker->property("selectedFolder").toUrl().toLocalFile()};
    QStringList paths;
    for (const auto& url : picker->property("selectedFiles").value<QList<QUrl>>())
        if (url.isLocalFile()) paths.append(url.toLocalFile());
    return paths;
}

inline QString pick(QQuickView* editor, Selection mode, const QString& title,
                    const QString& initial = {}, const QString& filters = {},
                    const QString& suffix = {}, QString* selectedFilter = nullptr)
{
    return select(editor, mode, title, initial, filters, suffix, selectedFilter).value(0);
}
}
