#include "CloudProvider.h"
#include <cmath>

#include <QJsonValue>

#include <algorithm>

void registerBuiltInCloudProviders(CloudProviderRegistry& registry);   // CloudProviders.cpp

namespace {
QVariant toTyped(const CloudOption& o, const QVariant& v, QString* error)
{
    switch (o.type) {
    case CloudOption::Type::Toggle: {
        if (v.metaType().id() == QMetaType::Bool) return v.toBool();
        const QString s = v.toString().trimmed().toLower();
        if (s == QLatin1String("true") || s == QLatin1String("1") || s == QLatin1String("yes") || s == QLatin1String("on")) return true;
        if (s == QLatin1String("false") || s == QLatin1String("0") || s == QLatin1String("no") || s == QLatin1String("off")) return false;
        *error = QStringLiteral("option '%1' must be true or false").arg(o.id);
        return {};
    }
    case CloudOption::Type::Integer: {
        bool ok = false;
        const double d = v.metaType().id() == QMetaType::QString ? v.toString().trimmed().toDouble(&ok) : v.toDouble(&ok);
        if (!ok || !std::isfinite(d) || std::fabs(d) > 2147483647.0 || d != std::floor(d)) { *error = QStringLiteral("option '%1' must be a whole number").arg(o.id); return {}; }
        const int n = int(d);
        const bool auto0 = o.zeroMeansAuto && n == 0;
        if (!auto0 && (n < o.minValue || n > o.maxValue)) {
            *error = QStringLiteral("option '%1' must be between %2 and %3%4").arg(o.id).arg(o.minValue).arg(o.maxValue)
                         .arg(o.zeroMeansAuto ? QStringLiteral(" (or 0 for the default)") : QString());
            return {};
        }
        return n;
    }
    case CloudOption::Type::Choice: {
        const QString s = v.toString().trimmed();
        for (const auto& c : o.choices)
            if (c.first.compare(s, Qt::CaseInsensitive) == 0) return c.first;
        QStringList all;
        for (const auto& c : o.choices) all << c.first;
        *error = QStringLiteral("option '%1' must be one of: %2").arg(o.id, all.join(QStringLiteral(", ")));
        return {};
    }
    }
    return {};
}
} // namespace

QVariantMap CloudProvider::resolve(const QVariantMap& raw, QString* error) const
{
    QString scratch;
    QString& err = error ? *error : scratch;
    err.clear();
    const std::vector<CloudOption> schema = options();
    for (auto it = raw.constBegin(); it != raw.constEnd(); ++it) {
        const bool known = std::any_of(schema.begin(), schema.end(), [&](const CloudOption& o) { return o.id == it.key(); });
        if (!known) { err = QStringLiteral("%1 has no option '%2'").arg(displayName(), it.key()); return {}; }
    }
    QVariantMap out;
    for (const CloudOption& o : schema) {
        if (!raw.contains(o.id)) { out.insert(o.id, o.defaultValue); continue; }
        QString e;
        const QVariant v = toTyped(o, raw.value(o.id), &e);
        if (!e.isEmpty()) { err = e; return {}; }
        out.insert(o.id, v);
    }
    err = crossCheck(out);
    return err.isEmpty() ? out : QVariantMap();
}

QVariantList CloudProvider::describeOptions() const
{
    QVariantList list;
    for (const CloudOption& o : options()) {
        QVariantList choices;
        for (const auto& c : o.choices) choices.append(QVariantMap{{"value", c.first}, {"label", c.second}});
        const char* type = o.type == CloudOption::Type::Toggle ? "toggle" : o.type == CloudOption::Type::Integer ? "integer" : "choice";
        list.append(QVariantMap{{"id", o.id}, {"label", o.label}, {"help", o.help}, {"type", QString::fromLatin1(type)},
                                {"default", o.defaultValue}, {"choices", choices}, {"min", o.minValue}, {"max", o.maxValue},
                                {"zeroMeansAuto", o.zeroMeansAuto}, {"group", o.group}});
    }
    return list;
}

CloudProviderRegistry::CloudProviderRegistry() = default;

CloudProviderRegistry& CloudProviderRegistry::instance()
{
    static CloudProviderRegistry* reg = [] {
        auto* r = new CloudProviderRegistry();
        registerBuiltInCloudProviders(*r);
        return r;
    }();
    return *reg;
}

void CloudProviderRegistry::unregisterProvider(const QString& id)
{
    for (auto it = m_providers.begin(); it != m_providers.end(); ++it)
        if ((*it)->id() == id) { m_providers.erase(it); return; }
}

void CloudProviderRegistry::registerProvider(std::unique_ptr<CloudProvider> provider)
{
    if (!provider) return;
    for (auto& p : m_providers)
        if (p->id() == provider->id()) { p = std::move(provider); return; }
    m_providers.push_back(std::move(provider));
}

const CloudProvider* CloudProviderRegistry::find(const QString& id) const
{
    for (const auto& p : m_providers)
        if (p->id().compare(id, Qt::CaseInsensitive) == 0) return p.get();
    return nullptr;
}

const CloudProvider* CloudProviderRegistry::forBackend(MeshGenPredictor::Backend backend) const
{
    for (const auto& p : m_providers)
        if (p->backend() == backend) return p.get();
    return nullptr;
}

QStringList CloudProviderRegistry::ids() const
{
    QStringList l;
    for (const auto& p : m_providers) l << p->id();
    return l;
}

QVariantList CloudProviderRegistry::describeAll() const
{
    QVariantList l;
    for (const auto& p : m_providers)
        l.append(QVariantMap{{"id", p->id()}, {"name", p->displayName()}, {"options", p->describeOptions()}});
    return l;
}

QVariantMap cloudOptionsFromPairs(const CloudProvider& provider, const QStringList& pairs, QString* error)
{
    QVariantMap m;
    for (const QString& p : pairs) {
        const int eq = p.indexOf(QLatin1Char('='));
        if (eq <= 0) { if (error) *error = QStringLiteral("provider option '%1' must be key=value").arg(p); return {}; }
        m.insert(p.left(eq).trimmed(), p.mid(eq + 1));
    }
    return m;   // typing/validation happens in CloudProvider::resolve (it accepts strings for every type)
}
