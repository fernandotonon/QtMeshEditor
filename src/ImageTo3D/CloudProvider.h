#ifndef CLOUD_PROVIDER_H
#define CLOUD_PROVIDER_H

#include "MeshGenPredictor.h"

#include <QList>
#include <QPair>
#include <QString>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>

#include <memory>
#include <vector>

/// One user-selectable setting of a cloud image-to-3D service. Providers DESCRIBE their settings with these; the
/// Inspector, the CLI (`--provider-option key=value`) and MCP (`provider_options`) all read the same description,
/// so a new provider needs no UI/CLI/MCP code of its own.
struct CloudOption {
    enum class Type { Choice, Integer, Toggle };
    QString id;                                   ///< wire-independent key ("tier", "polygon_budget", ...)
    QString label;
    QString help;
    Type type = Type::Choice;
    QVariant defaultValue;
    QList<QPair<QString, QString>> choices;       ///< Choice: value -> label
    int minValue = 0, maxValue = 0;               ///< Integer: allowed range; `zeroMeansAuto` also allows 0
    bool zeroMeansAuto = false;
    QString group;                                ///< optional heading ("Geometry", "Texture", ...)
};

/// A cloud image-to-3D service (Meshy, Rodin, ...). To add one: derive, describe the options, implement
/// `predict`, and register it in CloudProviders.cpp. Credentials/consent differ per service and stay with the
/// provider's own settings class; this interface covers what is common: identity, options and generation.
class CloudProvider {
public:
    virtual ~CloudProvider() = default;

    virtual QString id() const = 0;                              ///< "meshy", "rodin" (also the --backend / `backend` value)
    virtual QString displayName() const = 0;
    virtual MeshGenPredictor::Backend backend() const = 0;
    virtual std::vector<CloudOption> options() const = 0;
    /// Short human text about what the chosen settings will cost ("about 20 credits"); empty = unknown.
    virtual QString costHint(const QVariantMap& resolved) const { Q_UNUSED(resolved); return {}; }
    /// Settings that are individually valid but cannot be combined. Return an error text, empty = fine.
    virtual QString crossCheck(const QVariantMap& resolved) const { Q_UNUSED(resolved); return {}; }
    virtual MeshGenPredictor::Result predict(const QImage& image, const MeshGenPredictor::Options& opts,
                                             const MeshGenPredictor::ProgressFn& progress) const = 0;

    /// Validate `raw` against the schema: unknown keys, wrong types, values outside the choices/range are errors
    /// (never silently dropped - a mistyped option must not look like it worked). Missing keys get their default.
    QVariantMap resolve(const QVariantMap& raw, QString* error) const;
    /// The schema as QML/JSON friendly maps: [{id,label,help,type,default,choices:[{value,label}],min,max,group}].
    QVariantList describeOptions() const;
};

class CloudProviderRegistry {
public:
    static CloudProviderRegistry& instance();
    /// Takes ownership. A second provider with the same id replaces the first (tests register fakes).
    void unregisterProvider(const QString& id);   // tests / hot-unplug
    void registerProvider(std::unique_ptr<CloudProvider> provider);
    const CloudProvider* find(const QString& id) const;
    const CloudProvider* forBackend(MeshGenPredictor::Backend backend) const;
    QStringList ids() const;
    QVariantList describeAll() const;   ///< [{id,name,options:[...]}]

private:
    CloudProviderRegistry();
    std::vector<std::unique_ptr<CloudProvider>> m_providers;
};

/// Parses "key=value" strings (CLI) into a QVariantMap with schema-aware typing, so "--provider-option
/// polygon_budget=20000" becomes an int and "ta_pose=true" a bool. Errors name the offending option.
QVariantMap cloudOptionsFromPairs(const CloudProvider& provider, const QStringList& pairs, QString* error);

#endif
