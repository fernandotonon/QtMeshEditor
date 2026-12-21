import QtQuick
import QtQuick.Controls.Basic
import "qrc:/menus"

ThemedMenu {
    id: root
    property var commands

    // Build each level on demand so changes to recent files and action
    // visibility are reflected the next time the menu opens.
    function populate(menu, tree) {
        while (menu.count) {
            const nested = menu.menuAt(0)
            if (nested) menu.removeMenu(nested)
            else menu.removeItem(menu.itemAt(0))
        }
        if (!tree) return
        for (const entry of tree.entries) {
            if (!entry.command.visible) continue
            if (entry.separator) menu.addItem(separator.createObject(null))
            else if (entry.hasMenu)
                menu.addMenu(branch.createObject(menu, { title: entry.command.text, tree: entry.submenu }))
            else menu.addItem(leaf.createObject(null, { entry: entry }))
        }
    }
    onAboutToShow: populate(root, commands)
    Component {
        id: branch
        ThemedMenu {
            required property var tree
            onAboutToShow: root.populate(this, tree)
        }
    }
    Component { id: separator; ThemedMenuSeparator {} }
    Component {
        id: leaf
        ThemedMenuItem {
            required property var entry
            readonly property var command: entry.command
            objectName: command ? command.objectName + "MenuItem" : ""
            text: command?.text ?? ""
            shortcutText: entry.shortcut ?? ""
            enabled: !!command && command.enabled
            checkable: !!command && command.checkable
            checked: !!command && command.checked
            onTriggered: command.trigger()
        }
    }
}
