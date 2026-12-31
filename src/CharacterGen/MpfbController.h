#ifndef CHARACTERGEN_MPFBCONTROLLER_H
#define CHARACTERGEN_MPFBCONTROLLER_H

// Inspector "Character (MPFB)" (Object mode, epic #1232): the MakeHuman-based body with macro sliders, fitted skin / eyes / hair /
// clothes. One undoable Generate; with "live" the panel swaps the character it made (merged into one undo step) when a slider is released.
// The data (~135 MB, CC0) is fetched on first use (CharacterAssets::ensureMpfbBlocking) and cached for the process.

#include "MpfbBody.h"

#include <QJsonObject>
#include <QObject>
#include <QQmlEngine>
#include <QStringList>
#include <QVariantMap>

#include <memory>

namespace CharacterGen {
namespace Mpfb {

/// Shared, lazily loaded data (fetches it when the default location is empty). Null + `error` when unavailable.
std::shared_ptr<const Data> sharedData(QString* error = nullptr);
std::shared_ptr<const AssetPack> sharedPack(QString* error = nullptr);

/// Read build parameters from a JSON object (MCP / panel): gender age muscle weight height proportions (0..1), race ("asian" | "caucasian"
/// | "african" | [a, c, f]), eyes, eyebrows, eyelashes, teeth, tongue, hair, clothes (array), skin_texture, skin (#rrggbb or name),
/// expressions, details ({target: weight}), facing_z. Unknown names are reported against the asset pack. False + `error` on a bad value.
bool paramsFromJson(const QJsonObject& args, const AssetPack* pack, const Data* data, Params& out, QString* error);

}  // namespace Mpfb
}  // namespace CharacterGen

class MpfbController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool dataPresent READ dataPresent NOTIFY statusChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY statusChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QStringList hairNames READ hairNames NOTIFY statusChanged)
    Q_PROPERTY(QStringList eyeColours READ eyeColours NOTIFY statusChanged)
    Q_PROPERTY(QStringList outfits READ outfits NOTIFY statusChanged)
    Q_PROPERTY(QStringList shoes READ shoes NOTIFY statusChanged)
    Q_PROPERTY(QStringList hats READ hats NOTIFY statusChanged)
    Q_PROPERTY(QStringList eyebrowNames READ eyebrowNames NOTIFY statusChanged)
    Q_PROPERTY(QStringList skinNames READ skinNames NOTIFY statusChanged)
    Q_PROPERTY(QVariantList hairColourPresets READ hairColourPresets CONSTANT)

public:
    static MpfbController* instance();
    static MpfbController* qmlInstance(QQmlEngine*, QJSEngine*);
    static void kill();

    bool dataPresent() const;
    bool busy() const { return m_busy; }
    QString status() const { return m_status; }
    QStringList hairNames() const;
    QStringList eyeColours() const;
    QStringList outfits() const;
    QStringList shoes() const;
    QStringList hats() const;
    QStringList eyebrowNames() const;
    QStringList skinNames() const;

    /// Build a character from `settings` (the keys of paramsFromJson). `replace`: swap the one this controller made last (one undo step
    /// per generation either way). Returns "" or an error message.
    Q_INVOKABLE QString generate(const QVariantMap& settings, bool replace);
    Q_INVOKABLE bool hasCharacter() const;
    /// The colour dialog (the same non-native one as the brush colour): "#rrggbb", or empty when cancelled.
    Q_INVOKABLE QString pickColour(const QString& initial) const;
    QVariantList hairColourPresets() const;
    /// The picker thumbnail of an asset (kind: hair, clothes, eyebrows) as a data: URL; empty when the pack has none.
    Q_INVOKABLE QString thumbnail(const QString& kind, const QString& name) const;
    /// Fetch the data now (blocking).
    Q_INVOKABLE QString download();

signals:
    void statusChanged();

private:
    MpfbController() = default;
    void setStatus(const QString& s, bool busy);

    static MpfbController* s_instance;
    bool m_busy = false;
    QString m_status;
    QString m_currentNode;
    bool m_haveParams = false;
    CharacterGen::Mpfb::Params m_currentParams;
};

#endif
