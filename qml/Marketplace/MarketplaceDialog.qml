import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import MaterialEditorQML 1.0
import PropertiesPanel 1.0
import Marketplace 1.0

// Epic #934 Track A: browse the QtMesh Cloud marketplace, inspect a listing and
// import its files. Browsing is anonymous; downloading asks the user to sign in.
Window {
    id: dialog
    EditorPalette { id: colors }
    title: MarketplaceController.viewingDetail && MarketplaceController.detail.title
           ? MarketplaceController.detail.title : "Asset Library"
    width: 920
    height: 620
    minimumWidth: 720
    minimumHeight: 460
    flags: Qt.Dialog
    color: PropertiesPanelController.panelColor

    property string statusMessage: ""
    property bool statusIsError: false

    function open() {
        statusMessage = ""
        statusIsError = false
        show()
        raise()
        requestActivate()
        if (MarketplaceController.listings.length === 0)
            MarketplaceController.refresh()
    }

    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_Escape) {
            if (MarketplaceController.viewingDetail)
                MarketplaceController.closeDetail()
            else
                dialog.close()
            event.accepted = true
        }
    }

    Connections {
        target: MarketplaceController
        function onSignInRequired() {
            dialog.statusMessage = "Sign in to QtMesh Cloud to download assets."
            dialog.statusIsError = true
        }
        function onDownloadFailed(error) {
            dialog.statusMessage = "Download failed: " + error
            dialog.statusIsError = true
        }
        function onAssetReady(path) {
            dialog.statusMessage = ""
        }
    }

    component InspectorButton: Rectangle {
        id: btn
        property string label: ""
        property bool buttonEnabled: true
        property bool accent: false
        signal clicked()
        activeFocusOnTab: buttonEnabled
        implicitWidth: labelText.implicitWidth + 18
        implicitHeight: 26
        radius: 3
        color: btnMa.containsMouse && buttonEnabled
            ? PropertiesPanelController.highlightColor
            : (accent ? PropertiesPanelController.highlightColor : PropertiesPanelController.headerColor)
        border.color: btn.activeFocus ? PropertiesPanelController.highlightColor
                                      : PropertiesPanelController.borderColor
        border.width: btn.activeFocus ? 2 : 1
        opacity: buttonEnabled ? 1.0 : 0.45
        Text {
            id: labelText
            anchors.centerIn: parent
            text: btn.label
            color: PropertiesPanelController.textColor
            font.pixelSize: 11
        }
        MouseArea {
            id: btnMa
            anchors.fill: parent
            hoverEnabled: true
            enabled: btn.buttonEnabled
            cursorShape: btn.buttonEnabled ? Qt.PointingHandCursor : Qt.ForbiddenCursor
            onClicked: btn.clicked()
        }
        Keys.onReturnPressed: if (buttonEnabled) clicked()
        Keys.onSpacePressed: if (buttonEnabled) clicked()
    }

    component Chip: Rectangle {
        id: chip
        property string label: ""
        property bool selected: false
        signal clicked()
        implicitWidth: chipText.implicitWidth + 16
        implicitHeight: 22
        radius: 11
        color: selected ? PropertiesPanelController.highlightColor : PropertiesPanelController.headerColor
        border.color: PropertiesPanelController.borderColor
        Text {
            id: chipText
            anchors.centerIn: parent
            text: chip.label
            color: PropertiesPanelController.textColor
            font.pixelSize: 11
        }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: chip.clicked()
        }
    }

    component Tag: Rectangle {
        property string label: ""
        property color fill: PropertiesPanelController.panelColor
        implicitWidth: tagText.implicitWidth + 10
        implicitHeight: 16
        radius: 3
        color: fill
        border.color: PropertiesPanelController.borderColor
        Text {
            id: tagText
            anchors.centerIn: parent
            text: parent.label
            color: PropertiesPanelController.textColor
            font.pixelSize: 9
        }
    }

    component InspectorLabel: Text {
        color: PropertiesPanelController.textColor
        font.pixelSize: 11
        wrapMode: Text.WordWrap
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 10

        // ---------------- browse header ----------------
        ColumnLayout {
            Layout.fillWidth: true
            visible: !MarketplaceController.viewingDetail
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                InspectorLabel {
                    text: "Asset Library"
                    font.pixelSize: 15
                    font.bold: true
                    Layout.fillWidth: true
                }
                InspectorLabel {
                    text: MarketplaceController.signedIn ? "Signed in" : "Browsing anonymously — sign in to download"
                    opacity: 0.7
                }
                InspectorButton {
                    label: "Refresh"
                    buttonEnabled: !MarketplaceController.loading
                    onClicked: MarketplaceController.refresh()
                }
            }

            TextField {
                id: searchField
                Layout.fillWidth: true
                placeholderText: "Search assets…"
                font.pixelSize: 12
                onTextChanged: searchDebounce.restart()
                Timer {
                    id: searchDebounce
                    interval: 350
                    onTriggered: MarketplaceController.query = searchField.text
                }
            }

            Flow {
                Layout.fillWidth: true
                spacing: 6
                Chip {
                    label: "All"
                    selected: MarketplaceController.category === ""
                    onClicked: MarketplaceController.category = ""
                }
                Repeater {
                    model: MarketplaceController.categories
                    delegate: Chip {
                        required property string modelData
                        label: modelData.charAt(0).toUpperCase() + modelData.slice(1)
                        selected: MarketplaceController.category === modelData
                        onClicked: MarketplaceController.category = modelData
                    }
                }
            }
        }

        // ---------------- detail header ----------------
        RowLayout {
            Layout.fillWidth: true
            visible: MarketplaceController.viewingDetail
            InspectorButton {
                label: "← Back"
                onClicked: MarketplaceController.closeDetail()
            }
            InspectorLabel {
                text: MarketplaceController.detail.title || ""
                font.pixelSize: 15
                font.bold: true
                Layout.fillWidth: true
                elide: Text.ElideRight
                wrapMode: Text.NoWrap
            }
            InspectorButton {
                label: "Open on web"
                onClicked: MarketplaceController.openInBrowser()
            }
        }

        InspectorLabel {
            Layout.fillWidth: true
            visible: dialog.statusMessage.length > 0
            text: dialog.statusMessage
            color: dialog.statusIsError ? colors.errorText : colors.readyText
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: PropertiesPanelController.headerColor
            border.color: PropertiesPanelController.borderColor
            radius: 4

            // ---------------- grid ----------------
            GridView {
                id: grid
                anchors.fill: parent
                anchors.margins: 8
                visible: !MarketplaceController.viewingDetail
                         && MarketplaceController.listings.length > 0
                clip: true
                cellWidth: Math.floor(width / Math.max(1, Math.floor(width / 210)))
                cellHeight: 232
                model: MarketplaceController.listings
                onAtYEndChanged: if (atYEnd && MarketplaceController.hasMore)
                                     MarketplaceController.loadMore()
                ScrollBar.vertical: ScrollBar {}

                delegate: Item {
                    id: cell
                    required property var modelData
                    width: grid.cellWidth
                    height: grid.cellHeight

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 5
                        radius: 4
                        color: PropertiesPanelController.panelColor
                        border.color: cellMa.containsMouse ? PropertiesPanelController.highlightColor
                                                           : PropertiesPanelController.borderColor
                        activeFocusOnTab: true
                        Keys.onReturnPressed: MarketplaceController.openDetail(cell.modelData.ownerSlug, cell.modelData.slug)

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 5
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 110
                                color: PropertiesPanelController.headerColor
                                radius: 3
                                Image {
                                    anchors.fill: parent
                                    anchors.margins: 2
                                    source: cell.modelData.thumbnail
                                    fillMode: Image.PreserveAspectFit
                                    asynchronous: true
                                    cache: true
                                    sourceSize.width: 400
                                    visible: status === Image.Ready
                                }
                                Text {
                                    anchors.centerIn: parent
                                    text: "No preview"
                                    color: PropertiesPanelController.textColor
                                    opacity: 0.4
                                    font.pixelSize: 10
                                    visible: !cell.modelData.hasThumbnail
                                }
                            }
                            InspectorLabel {
                                Layout.fillWidth: true
                                text: cell.modelData.title
                                font.bold: true
                                maximumLineCount: 2
                                elide: Text.ElideRight
                            }
                            InspectorLabel {
                                Layout.fillWidth: true
                                text: "by " + cell.modelData.ownerName
                                opacity: 0.65
                                font.pixelSize: 10
                                wrapMode: Text.NoWrap
                                elide: Text.ElideRight
                            }
                            Flow {
                                Layout.fillWidth: true
                                spacing: 4
                                Tag {
                                    visible: cell.modelData.curated
                                    label: "Curated"
                                    fill: colors.readyFill
                                }
                                Tag {
                                    visible: cell.modelData.qualityGrade.length > 0
                                    label: "Quality " + cell.modelData.qualityGrade
                                    fill: colors.readyFill
                                }
                                Tag { label: cell.modelData.licenseLabel }
                                Repeater {
                                    model: cell.modelData.formats.slice(0, 3)
                                    delegate: Tag { required property string modelData; label: modelData }
                                }
                            }
                            Item { Layout.fillHeight: true }
                        }
                        MouseArea {
                            id: cellMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: MarketplaceController.openDetail(cell.modelData.ownerSlug,
                                                                        cell.modelData.slug)
                        }
                    }
                }
            }

            InspectorLabel {
                anchors.centerIn: parent
                width: parent.width - 40
                horizontalAlignment: Text.AlignHCenter
                visible: !MarketplaceController.viewingDetail
                         && MarketplaceController.listings.length === 0
                text: MarketplaceController.loading ? "Loading assets…"
                      : MarketplaceController.listError.length > 0
                        ? "Could not load the marketplace: " + MarketplaceController.listError
                        : "No assets match your search."
                color: MarketplaceController.listError.length > 0 ? colors.errorText
                                                                   : PropertiesPanelController.textColor
            }

            // ---------------- detail ----------------
            Flickable {
                id: detailView
                anchors.fill: parent
                anchors.margins: 12
                visible: MarketplaceController.viewingDetail
                clip: true
                contentWidth: width
                contentHeight: detailColumn.implicitHeight
                ScrollBar.vertical: ScrollBar {}

                ColumnLayout {
                    id: detailColumn
                    width: detailView.width
                    spacing: 10

                    InspectorLabel {
                        Layout.fillWidth: true
                        visible: MarketplaceController.detailLoading
                        text: "Loading…"
                    }
                    InspectorLabel {
                        Layout.fillWidth: true
                        visible: MarketplaceController.detailError.length > 0
                        text: MarketplaceController.detailError
                        color: colors.errorText
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 14
                        visible: !MarketplaceController.detailLoading
                                 && MarketplaceController.detail.title !== undefined
                        Rectangle {
                            Layout.preferredWidth: 260
                            Layout.preferredHeight: 200
                            color: PropertiesPanelController.panelColor
                            radius: 4
                            Image {
                                anchors.fill: parent
                                anchors.margins: 4
                                source: MarketplaceController.detail.thumbnail || ""
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignTop
                            spacing: 6
                            InspectorLabel {
                                Layout.fillWidth: true
                                text: "by " + (MarketplaceController.detail.ownerName || "")
                                opacity: 0.75
                            }
                            Flow {
                                Layout.fillWidth: true
                                spacing: 5
                                Tag {
                                    visible: MarketplaceController.detail.curated === true
                                    label: "Curated"
                                    fill: colors.readyFill
                                }
                                Tag {
                                    visible: (MarketplaceController.detail.qualityGrade || "").length > 0
                                    label: "QtMesh Certified " + (MarketplaceController.detail.qualityGrade || "")
                                           + (MarketplaceController.detail.qualityScore >= 0
                                              ? " · " + MarketplaceController.detail.qualityScore : "")
                                    fill: colors.readyFill
                                }
                                Tag { label: MarketplaceController.detail.licenseLabel || "" }
                                Tag { label: MarketplaceController.detail.sizeText || "" }
                                Tag { label: (MarketplaceController.detail.category || "") }
                            }
                            InspectorLabel {
                                Layout.fillWidth: true
                                text: MarketplaceController.detail.notice || ""
                                color: colors.pendingText
                            }
                            InspectorLabel {
                                Layout.fillWidth: true
                                text: MarketplaceController.detail.description || ""
                            }
                        }
                    }

                    InspectorLabel {
                        visible: MarketplaceController.detailFiles.length > 0
                        text: "Files you can import"
                        font.bold: true
                    }

                    Repeater {
                        model: MarketplaceController.detailFiles
                        delegate: Rectangle {
                            id: fileRow
                            required property var modelData
                            Layout.fillWidth: true
                            implicitHeight: 40
                            radius: 4
                            color: PropertiesPanelController.panelColor
                            border.color: PropertiesPanelController.borderColor
                            RowLayout {
                                anchors.fill: parent
                                anchors.margins: 8
                                spacing: 10
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 0
                                    InspectorLabel {
                                        Layout.fillWidth: true
                                        text: fileRow.modelData.name
                                        font.bold: true
                                        wrapMode: Text.NoWrap
                                        elide: Text.ElideMiddle
                                    }
                                    InspectorLabel {
                                        text: fileRow.modelData.sizeText
                                              + (fileRow.modelData.stats.length > 0
                                                 ? " · " + fileRow.modelData.stats : "")
                                        opacity: 0.65
                                        font.pixelSize: 10
                                    }
                                }
                                InspectorButton {
                                    accent: true
                                    label: MarketplaceController.signedIn ? "Import" : "Sign in to import"
                                    buttonEnabled: !MarketplaceController.downloading
                                    onClicked: {
                                        dialog.statusMessage = ""
                                        MarketplaceController.download(fileRow.modelData.id)
                                    }
                                }
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        visible: MarketplaceController.downloading
                        InspectorLabel {
                            Layout.fillWidth: true
                            text: MarketplaceController.downloadStatus
                        }
                        InspectorButton {
                            label: "Cancel"
                            onClicked: MarketplaceController.cancelDownload()
                        }
                    }
                }
            }
        }
    }
}
