#include "PS1RipLegalityDialog.h"
#include <QSettings>

namespace {
constexpr auto kSettingsGroup = "ps1Rip";
constexpr auto kAckKey = "acknowledged";
} // namespace

bool PS1RipLegalityDialog::isAcknowledged()
{
    return QSettings().value(QString::fromLatin1(kSettingsGroup) + QLatin1Char('/')
                             + QString::fromLatin1(kAckKey),
                         false)
        .toBool();
}

void PS1RipLegalityDialog::setAcknowledged(bool value)
{
    QSettings().setValue(QString::fromLatin1(kSettingsGroup) + QLatin1Char('/')
                           + QString::fromLatin1(kAckKey),
                       value);
}
