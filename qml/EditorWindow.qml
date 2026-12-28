import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs as Dialogs
import WelcomeScreen 1.0
import "qrc:/menus"

Rectangle {
    id: editor
    objectName: "editorWindow"
    color: colors.window
    SystemPalette { id: colors }
    property var viewports: []
    property bool stacked: false
    property bool chatOpen: false
    property alias activeTool: panels.activeTool
    property alias selection: status.selection
    property alias message: status.message
    property alias logDocument: panels.logDocument
    readonly property bool canvasActive: header.canvasActive
    readonly property bool editorActive: header.editorActive
    onEditorActiveChanged: if (editorActive) editor.forceActiveFocus()

    function openModelSettings() {
        modelSettings.active = true
        if (modelSettings.item) {
            modelSettings.item.popupType = Popup.Window
            modelSettings.item.open()
        }
    }
    Loader {
        id: modelSettings
        anchors.centerIn: parent
        active: false
        source: "qrc:/MaterialEditorQML/AISettingsDialog.qml"
    }
    Connections {
        target: editorHost
        function onPrimitiveRequested(type) {
            primitive.typeName = type
            primitiveName.text = ""
            primitive.open()
            primitiveName.forceActiveFocus()
        }
        function onColorRequested(target, initial) {
            picker.purpose = target
            picker.selectedColor = initial
            picker.open()
        }
    }
    Dialogs.ColorDialog {
        id: picker
        property string purpose
        options: Dialogs.ColorDialog.ShowAlphaChannel
        onAccepted: editorHost.acceptColor(purpose, selectedColor)
    }
    Dialog {
        id: primitive
        objectName: "createPrimitive"
        property string typeName
        title: qsTr("New %1").arg(typeName)
        popupType: Popup.Window
        anchors.centerIn: parent
        modal: true
        padding: 14
        // Explicit size: a Window popup does not grow to fit its content, which cut the field.
        width: 380
        height: implicitHeaderHeight + implicitContentHeight + implicitFooterHeight + topPadding + bottomPadding + 16
        standardButtons: Dialog.Ok | Dialog.Cancel
        onAccepted: editorHost.createPrimitive(typeName, primitiveName.text.trim())
        palette.window: colors.window
        palette.windowText: colors.text
        palette.text: colors.text
        palette.base: colors.base
        palette.button: colors.window
        palette.buttonText: colors.text
        palette.highlight: colors.highlight
        palette.highlightedText: colors.highlightedText
        background: Rectangle {
            color: colors.window
            radius: 6
            border.color: colors.mid
        }
        header: Label {
            text: primitive.title
            color: colors.text
            font.pixelSize: 13
            font.bold: true
            leftPadding: 14
            topPadding: 12
            bottomPadding: 2
        }
        footer: DialogButtonBox {
            standardButtons: primitive.standardButtons
            alignment: Qt.AlignRight
            spacing: 6
            padding: 10
            background: Item {}
            delegate: Button {
                id: dlgBtn
                implicitHeight: 26
                implicitWidth: Math.max(72, contentItem.implicitWidth + 24)
                font.pixelSize: 11
                hoverEnabled: true
                highlighted: DialogButtonBox.buttonRole === DialogButtonBox.AcceptRole
                contentItem: Text {
                    text: dlgBtn.text
                    font: dlgBtn.font
                    color: colors.text
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                background: OptionBackground {
                    focused: dlgBtn.hovered || dlgBtn.visualFocus || dlgBtn.highlighted
                    selected: dlgBtn.down
                }
            }
        }
        TextField {
            id: primitiveName
            width: primitive.availableWidth
            implicitHeight: 30
            font.pixelSize: 12
            placeholderText: primitive.typeName
            color: colors.text
            placeholderTextColor: colors.placeholderText
            selectionColor: colors.highlight
            selectedTextColor: colors.highlightedText
            onAccepted: primitive.accept()
            background: Rectangle {
                color: colors.base
                radius: 4
                border.color: primitiveName.activeFocus ? colors.accent : colors.mid
                border.width: primitiveName.activeFocus ? 2 : 1
            }
        }
    }
    Instantiator {
        model: editorShortcuts
        delegate: Shortcut {
            required property var modelData
            sequence: modelData.shortcut
            enabled: editor.editorActive && !WelcomeScreenController.visible
                     && !!modelData.command && modelData.command.enabled
            onActivated: modelData.command.trigger()
        }
    }

    component Divider: Rectangle {
        implicitWidth: 5
        implicitHeight: 5
        color: SplitHandle.hovered || SplitHandle.pressed ? colors.highlight : colors.mid
    }

    ColumnLayout {
        anchors.fill: parent
        visible: !WelcomeScreenController.visible
        spacing: 0
        RowLayout {
            objectName: "editorMenuBar"
            Layout.fillWidth: true
            Layout.leftMargin: 5
            Layout.preferredHeight: 27
            spacing: 1
            Repeater {
                model: editorMenus.entries
                delegate: ToolButton {
                    id: menuButton
                    required property var modelData
                    text: (modelData.command?.text ?? "").replace("&", "")
                    objectName: "menu" + text
                    visible: editor.editorActive || ["Workspace", "Help"].includes(text)
                    implicitHeight: 25
                    horizontalPadding: 10
                    font.pixelSize: 12
                    hoverEnabled: true
                    highlighted: dropdown.opened
                    background: OptionBackground {
                        focused: menuButton.hovered || menuButton.visualFocus || menuButton.highlighted
                    }
                    contentItem: Text {
                        text: menuButton.text
                        font: menuButton.font
                        color: menuButton.highlighted ? colors.accent : colors.text
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    onClicked: dropdown.popup(0, height)
                    EditorMenu {
                        id: dropdown
                        objectName: menuButton.objectName + "Popup"
                        title: menuButton.text
                        commands: menuButton.modelData.submenu
                    }
                }
            }
            Item { Layout.fillWidth: true }
        }
        EditorHeader {
            id: header
            objectName: "editorHeader"
            Layout.fillWidth: true
            showTools: toolsCommand.checked
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0
            visible: editor.editorActive
            ToolRail {
                objectName: "toolRail"
                visible: railCommand.checked
                Layout.fillHeight: true
            }
            SplitView {
                objectName: "editorSplit"
                Layout.fillWidth: true
                Layout.fillHeight: true
                handle: Divider {}
                SplitView {
                    orientation: Qt.Vertical
                    handle: Divider {}
                    SplitView.fillWidth: true
                    SplitView.minimumWidth: 280
                    EditorViews {
                        SplitView.fillHeight: true
                        SplitView.minimumHeight: 140
                        views: editor.viewports
                        stacked: editor.stacked
                    }
                    EditorPanels {
                        id: panels
                        SplitView.preferredHeight: 205
                        SplitView.minimumHeight: 100
                        visible: hasPanels
                    }
                }
                Loader {
                    objectName: "inspector"
                    visible: inspectorCommand.checked
                    SplitView.preferredWidth: 340
                    SplitView.minimumWidth: 250
                    source: "qrc:/PropertiesPanel/PropertiesPanel.qml"
                    onLoaded: item.bottomToolHost = editorHost
                }
                ColumnLayout {
                    objectName: "chatPanel"
                    visible: editor.chatOpen
                    SplitView.preferredWidth: 330
                    SplitView.minimumWidth: 220
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 8
                        Text { text: qsTr("AI Chat"); color: colors.text; Layout.fillWidth: true }
                        EditorButton {
                            compact: true
                            text: "×"
                            hint: qsTr("Close AI Chat")
                            onClicked: editor.chatOpen = false
                        }
                    }
                    Loader {
                        id: chat
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        active: false
                        source: "qrc:/AIChatPanel/AIChatPanel.qml"
                        onVisibleChanged: if (visible) { active = true; forceActiveFocus() }
                        onLoaded: item.forceActiveFocus()
                    }
                }
            }
        }
        EditorStatus {
            id: status
            objectName: "editorStatus"
            Layout.fillWidth: true
            Layout.preferredHeight: 26
            visible: editor.editorActive
        }
        Repeater {
            model: workspaceModules
            delegate: Loader {
                id: workspaceLoader
                required property var modelData
                objectName: modelData.id + "Workspace"
                Binding {
                    target: header
                    property: "workspaceTools"
                    when: workspaceLoader.visible && !!workspaceLoader.item?.headerTools
                    value: workspaceLoader.item?.headerTools ?? null
                }
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: modelData.id !== "editor" && !!modelData.command?.checked
                active: false
                source: modelData.entry
                onVisibleChanged: if (visible) {
                    active = true
                    forceActiveFocus()
                }
                onLoaded: if (modelData.id === "canvas") editorHost.canvasLoaded(item)
            }
        }
    }
    Loader {
        anchors.fill: parent
        active: WelcomeScreenController.visible
        source: "qrc:/WelcomeScreen/WelcomeScreen.qml"
    }
}
