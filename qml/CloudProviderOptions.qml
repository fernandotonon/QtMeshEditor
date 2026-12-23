pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import PropertiesPanel 1.0
import MaterialEditorQML 1.0
import AnimationControl 1.0

// Settings of a cloud image-to-3D provider (Meshy, Rodin, ...). Drawn entirely from the provider's own option
// description (MeshGenController.cloudProviders()), so a provider registered in C++ shows up here with no QML change.
// `values` holds the chosen settings (defaults first) and is what generateSelected() receives as provider_options.
Column {
    id: root
    property string providerId: ""
    property bool editable: true
    property var overrides: ({})
    // Defaults merged with what the user changed; recomputed from the schema, so a provider switch cannot leave stale values.
    readonly property var values: {
        var m = {}
        for (var i = 0; i < root.schema.length; ++i) m[root.schema[i].id] = root.schema[i]["default"]
        for (var k in root.overrides) if (k in m) m[k] = root.overrides[k]
        return m
    }
    readonly property var schema: {
        var all = MeshGenController.cloudProviders()
        for (var i = 0; i < all.length; ++i)
            if (all[i].id === root.providerId) return all[i].options
        return []
    }
    readonly property string error: root.providerId === "" ? "" : MeshGenController.cloudOptionsError(root.providerId, root.values)
    readonly property string cost: root.providerId === "" || root.error !== "" ? "" : MeshGenController.cloudCostHint(root.providerId, root.values)
    width: parent ? parent.width : 300
    spacing: 4

    function setValue(id, v) {
        var m = Object.assign({}, root.overrides)
        m[id] = v
        root.overrides = m
    }
    onProviderIdChanged: root.overrides = ({})

    Text {
        text: qsTr("Generation options")
        font.pixelSize: 11; font.bold: true
        color: PropertiesPanelController.textColor
    }
    Repeater {
        model: root.schema
        Column {
            id: row
            required property var modelData
            required property int index
            width: root.width
            spacing: 2
            Text {
                visible: row.index === 0 || root.schema[row.index - 1].group !== row.modelData.group
                text: row.modelData.group
                font.pixelSize: 10; opacity: 0.7
                color: PropertiesPanelController.textColor
            }
            Row {
                spacing: 6
                height: 26
                Text {
                    width: 110; height: parent.height
                    verticalAlignment: Text.AlignVCenter
                    text: row.modelData.label
                    font.pixelSize: 11
                    color: PropertiesPanelController.textColor
                    elide: Text.ElideRight
                }
                Loader {
                    height: parent.height
                    sourceComponent: row.modelData.type === "toggle" ? toggleC : row.modelData.type === "integer" ? intC : choiceC
                    property var opt: row.modelData
                }
            }
            Text {
                text: row.modelData.help
                visible: text !== ""
                width: parent.width - 8
                wrapMode: Text.Wrap
                font.pixelSize: 9; opacity: 0.6
                color: PropertiesPanelController.textColor
            }
        }
    }
    Text {
        visible: root.error !== ""
        width: parent.width - 8
        wrapMode: Text.Wrap
        font.pixelSize: 10
        color: "#e06c75"
        text: root.error
        objectName: "cloudOptionsError"
    }
    Text {
        visible: root.cost !== ""
        width: parent.width - 8
        wrapMode: Text.Wrap
        font.pixelSize: 10; opacity: 0.8
        color: PropertiesPanelController.textColor
        text: qsTr("Estimated cost: %1").arg(root.cost)
        objectName: "cloudOptionsCost"
    }

    Component {
        id: choiceC
        ThemedComboBox {
            id: combo
            property var opt: parent ? parent.opt : null
            width: 170; height: 26; font.pixelSize: 11
            enabled: root.editable
            textRole: "label"; valueRole: "value"
            model: combo.opt ? combo.opt.choices : []
            currentIndex: combo.opt ? Math.max(0, combo.indexOfValue(root.values[combo.opt.id])) : 0
            onActivated: root.setValue(opt.id, currentValue)
        }
    }
    Component {
        id: toggleC
        CheckBox {
            id: box
            property var opt: parent ? parent.opt : null
            enabled: root.editable
            checked: root.values[opt.id] === true
            indicator: Rectangle {
                x: box.leftPadding; y: box.height / 2 - height / 2
                implicitWidth: 16; implicitHeight: 16; radius: 2
                color: box.checked ? PropertiesPanelController.highlightColor : PropertiesPanelController.inputColor
                border.color: PropertiesPanelController.borderColor
                Text { anchors.centerIn: parent; text: "✓"; visible: box.checked; font.pixelSize: 11; color: "white" }
            }
            onToggled: root.setValue(opt.id, checked)
        }
    }
    Component {
        id: intC
        TextField {
            id: field
            property var opt: parent ? parent.opt : null
            width: 90; height: 26; font.pixelSize: 11
            enabled: root.editable
            color: PropertiesPanelController.textColor
            placeholderTextColor: Qt.rgba(1, 1, 1, 0.4)
            background: Rectangle { radius: 3; color: PropertiesPanelController.inputColor; border.color: field.activeFocus ? PropertiesPanelController.highlightColor : PropertiesPanelController.borderColor }
            placeholderText: opt && opt.zeroMeansAuto ? qsTr("auto") : ""
            inputMethodHints: Qt.ImhFormattedNumbersOnly
            text: root.values[opt.id] === 0 && opt.zeroMeansAuto ? "" : String(root.values[opt.id])
            validator: RegularExpressionValidator { regularExpression: /^-?\d{0,9}$/ }
            // Apply while typing, so clicking Generate right after typing never submits the previous value.
            onTextEdited: {
                if (/^-?\d{1,9}$/.test(text)) root.setValue(opt.id, parseInt(text))
                else if (text === "") root.setValue(opt.id, opt.zeroMeansAuto ? 0 : opt["default"])
            }
            onEditingFinished: root.setValue(opt.id, text === "" ? (opt.zeroMeansAuto ? 0 : opt["default"]) : parseInt(text))
        }
    }
}
