import QtQuick
import QtQuick.Controls.Basic

Menu {
    id: menu
    popupType: Popup.Window
    padding: 5
    overlap: 1
    // Size the menu to its longest action, including any shortcut or submenu arrow.
    implicitWidth: {
        let widest = 200
        for (let i = 0; i < menu.count; ++i) {
            const item = menu.itemAt(i)
            if (item) widest = Math.max(widest, item.implicitWidth)
        }
        return Math.min(460, Math.ceil(widest) + leftPadding + rightPadding + 6)
    }
    height: Math.min(implicitHeight, Screen.desktopAvailableHeight * 0.85)
    background: PopupSurface {}
    delegate: ThemedMenuItem {}
}
