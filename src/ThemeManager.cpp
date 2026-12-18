#include "ThemeManager.h"
#include "AppSettingsKeys.h"
#include <QGuiApplication>
#include <QPalette>
#include <QSettings>

ThemeManager* ThemeManager::m_pSingleton = nullptr;

ThemeManager* ThemeManager::instance()
{
    if (!m_pSingleton)
        m_pSingleton = new ThemeManager();
    return m_pSingleton;
}

ThemeManager* ThemeManager::qmlInstance(QQmlEngine* engine, QJSEngine* scriptEngine)
{
    Q_UNUSED(engine);
    Q_UNUSED(scriptEngine);
    auto* inst = instance();
    QQmlEngine::setObjectOwnership(inst, QQmlEngine::CppOwnership);
    return inst;
}

void ThemeManager::kill()
{
    delete m_pSingleton;
    m_pSingleton = nullptr;
}

void ThemeManager::applyThemePreference(const QString& themeValue)
{
    const QString themeLower = themeValue.trimmed().toLower();
    if (themeLower == QStringLiteral("dark") || themeLower == QStringLiteral("light")) {
        const bool dark = themeLower == QStringLiteral("dark");
        const QColor window(dark ? "#24272d" : "#f4f6f9");
        const QColor surface(dark ? "#2e323a" : "#ffffff");
        const QColor text(dark ? "#f0f3f8" : "#1b2533");
        const QColor secondary(dark ? "#bbc5d4" : "#48586b");
        const QColor accent(dark ? "#94c6ff" : "#1858a2");

        QPalette palette;
        palette.setColor(QPalette::Window, window);
        palette.setColor(QPalette::Base, surface);
        palette.setColor(QPalette::AlternateBase, surface);
        palette.setColor(QPalette::ToolTipBase, surface);
        palette.setColor(QPalette::Button, dark ? QColor("#3c434f") : surface);
        for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::ToolTipText}) {
            palette.setColor(role, text);
            palette.setColor(QPalette::Disabled, role, secondary);
        }
        palette.setColor(QPalette::Disabled, QPalette::Button, window);
        palette.setColor(QPalette::PlaceholderText, secondary);
        palette.setColor(QPalette::Light, QColor(dark ? "#2b4059" : "#e0eeff"));
        palette.setColor(QPalette::Midlight, QColor(dark ? "#505b69" : "#c9d3de"));
        palette.setColor(QPalette::Mid, QColor(dark ? "#525c6b" : "#c7d0dc"));
        palette.setColor(QPalette::Dark, secondary);
        palette.setColor(QPalette::Shadow, QColor(dark ? "#15181e" : "#8895a6"));
        palette.setColor(QPalette::Accent, accent);
        palette.setColor(QPalette::Link, accent);
        palette.setColor(QPalette::LinkVisited, QColor(dark ? "#cbb4fe" : "#6941a5"));
        // Highlight is a solid fill with its own foreground. Link is the
        // accent for text, outlines and icons drawn on normal surfaces.
        palette.setColor(QPalette::Highlight, QColor(dark ? "#285d9a" : "#1858a2"));
        palette.setColor(QPalette::HighlightedText, Qt::white);
        palette.setColor(QPalette::BrightText, Qt::white);
        QGuiApplication::setPalette(palette);
        return;
    }
    if (themeLower == QStringLiteral("custom")) {
        QSettings settings;
        const QColor custom = settings.value(QStringLiteral("customPalette")).value<QColor>();
        if (custom.isValid()) {
            QGuiApplication::setPalette(custom);
        }
    }
}

void ThemeManager::applySavedThemeFromSettings()
{
    QSettings settings;
    const QString appearanceTheme = settings.value(AppSettingsKeys::appearanceTheme()).toString().trimmed();
    const QString paletteTheme = settings.value(AppSettingsKeys::palette(), QStringLiteral("dark")).toString().trimmed();
    const QString paletteThemeLower = paletteTheme.toLower();
    const QString themeValue =
        paletteThemeLower == QStringLiteral("custom")
            ? paletteTheme
            : (appearanceTheme.isEmpty() ? paletteTheme : appearanceTheme);
    applyThemePreference(themeValue);
}

ThemeManager::ThemeManager() : QObject(nullptr)
{
    connect(qApp, &QGuiApplication::paletteChanged, this, &ThemeManager::themeChanged);
}

void ThemeManager::refreshTheme()
{
    emit themeChanged();
}

QColor ThemeManager::windowColor() const
{
    return QGuiApplication::palette().color(QPalette::Window);
}

QColor ThemeManager::panelColor() const
{
    return QGuiApplication::palette().color(QPalette::Window);
}

QColor ThemeManager::headerColor() const
{
    return QGuiApplication::palette().color(QPalette::AlternateBase);
}

QColor ThemeManager::inputColor() const
{
    return QGuiApplication::palette().color(QPalette::Base);
}

QColor ThemeManager::textColor() const
{
    return QGuiApplication::palette().color(QPalette::WindowText);
}

QColor ThemeManager::disabledTextColor() const
{
    return QGuiApplication::palette().color(QPalette::Disabled, QPalette::WindowText);
}

QColor ThemeManager::placeholderTextColor() const
{
    return QGuiApplication::palette().color(QPalette::PlaceholderText);
}

QColor ThemeManager::highlightColor() const
{
    return QGuiApplication::palette().color(QPalette::Highlight);
}

QColor ThemeManager::highlightedTextColor() const
{
    return QGuiApplication::palette().color(QPalette::HighlightedText);
}

QColor ThemeManager::buttonColor() const
{
    return QGuiApplication::palette().color(QPalette::Button);
}

QColor ThemeManager::buttonTextColor() const
{
    return QGuiApplication::palette().color(QPalette::ButtonText);
}

QColor ThemeManager::borderColor() const
{
    return QGuiApplication::palette().color(QPalette::Mid);
}

QColor ThemeManager::accentColor() const
{
    return QGuiApplication::palette().color(QPalette::Accent);
}

QString ThemeManager::themeName() const
{
    auto bg = QGuiApplication::palette().color(QPalette::Window);
    return bg.lightness() > 128 ? "light" : "dark";
}
