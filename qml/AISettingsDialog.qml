import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MaterialEditorQML 1.0

Dialog {
    id: aiSettingsDialog
    readonly property var audioLibrary: typeof studioModels !== "undefined" ? studioModels : null
    objectName: "aiModelSettings"
    title: "AI Model Settings"
    onClosed: {
        meshyKey.clear()
        meshyError.visible = false
        rodinKey.clear()
        rodinError.visible = false
    }
    modal: true
    width: 680
    height: 620

    property int tabMargin: 20

    EditorPalette { id: systemColors }
    readonly property bool darkTheme: systemColors.darkTheme
    readonly property color backgroundColor: systemColors.window
    readonly property color panelColor: systemColors.base
    readonly property color textColor: systemColors.windowText
    readonly property color secondaryText: systemColors.placeholderText
    readonly property color borderColor: systemColors.mid
    readonly property color accentColor: systemColors.accent
    readonly property color selectedFill: systemColors.light
    readonly property color readyText: systemColors.readyText
    readonly property color readyFill: systemColors.readyFill
    readonly property color pendingText: systemColors.pendingText
    readonly property color pendingFill: systemColors.pendingFill
    readonly property color errorText: systemColors.errorText

    readonly property var videos: AIModelCatalog.videoLibrary
    VideoInstallDialog {
        id: videoInstall
        onAccepted: aiSettingsDialog.videos.install(packageInfo.id)
    }

    property string pendingDeleteModelId: ""
    property string pendingDeleteModelName: ""
    property string pendingDeleteLlmFile: ""
    property string pendingDeleteLlmName: ""

    component SettingsButton: Button {
        id: button
        implicitHeight: 28
        horizontalPadding: 10
        font.pixelSize: 12
        contentItem: Text {
            text: button.text
            font: button.font
            color: button.enabled ? textColor : secondaryText
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 5
            color: !button.enabled ? backgroundColor : button.down || button.hovered
                ? selectedFill : systemColors.button
            border.color: button.visualFocus || button.hovered ? accentColor : borderColor
        }
    }

    component SettingsTab: TabButton {
        id: tab
        implicitHeight: 36
        horizontalPadding: 8
        contentItem: Text {
            text: tab.text
            font.pixelSize: 13
            font.weight: Font.DemiBold
            color: tab.checked ? accentColor : textColor
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            color: tab.checked || tab.hovered ? selectedFill : panelColor
            border.color: tab.visualFocus ? accentColor : "transparent"
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 2
                color: tab.checked ? accentColor : borderColor
            }
        }
    }

    component ModelStatus: Rectangle {
        id: status
        required property var manager
        required property string message
        readonly property bool loading: manager.isLoading
        readonly property bool ready: manager.modelLoaded && !loading
        readonly property color statusTextColor: loading ? pendingText : ready ? readyText : textColor
        Layout.fillWidth: true
        implicitHeight: 52
        color: loading ? pendingFill : ready ? readyFill : panelColor
        border.color: loading || ready ? Qt.alpha(statusTextColor, 0.5) : borderColor
        radius: 6
        RowLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 10
            Rectangle {
                id: statusDot
                implicitWidth: 10
                implicitHeight: 10
                radius: 5
                color: status.ready || status.loading ? status.statusTextColor : secondaryText
                SequentialAnimation on opacity {
                    running: status.loading
                    loops: Animation.Infinite
                    NumberAnimation { to: 0.3; duration: 500 }
                    NumberAnimation { to: 1.0; duration: 500 }
                    onStopped: statusDot.opacity = 1
                }
            }
            Text {
                Layout.fillWidth: true
                text: status.message
                color: status.statusTextColor
                font.pointSize: 11
                elide: Text.ElideMiddle
            }
            SettingsButton {
                text: qsTr("Unload")
                visible: status.ready
                onClicked: status.manager.unloadModel()
            }
        }
    }

    background: Rectangle {
        color: backgroundColor
        border.color: borderColor
        border.width: 1
        radius: 8
    }

    header: Rectangle {
        height: 50
        color: panelColor
        radius: 8

        Text {
            text: "AI Model Settings"
            font.pointSize: 14
            font.bold: true
            color: textColor
            anchors.centerIn: parent
        }

        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: borderColor
        }
    }

    contentItem: ColumnLayout {
        spacing: 0

        TabBar {
            id: tabBar
            Layout.fillWidth: true

            objectName: "modelSettingsTabs"
            background: Rectangle { color: panelColor }
            SettingsTab { text: qsTr("Models") }
            SettingsTab { text: qsTr("Download") }
            SettingsTab { text: qsTr("QtMesh Models"); width: implicitWidth + 12 }
            SettingsTab { text: qsTr("Settings") }
            SettingsTab {
                text: qsTr("Image Models")
                visible: MaterialEditorQML.stableDiffusionEnabled
                width: visible ? implicitWidth + 12 : 0
            }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: tabBar.currentIndex

            // ============ Models Tab ============
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true

                Flickable {
                    contentWidth: parent.width
                    contentHeight: modelsCol.implicitHeight

                    ColumnLayout {
                        id: modelsCol
                        width: parent.width - tabMargin * 2
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 15

                        Item { Layout.preferredHeight: 10 }

                        ModelStatus {
                            manager: LLMManager
                            message: loading ? "Loading model…"
                                : ready ? "Model loaded: " + manager.currentModelName : "No model loaded"
                        }

                        GroupBox {
                            Layout.fillWidth: true
                            title: "Available Models"

                            ColumnLayout {
                                anchors.fill: parent
                                spacing: 10

                                ThemedComboBox {
                                    id: modelCombo
                                    objectName: "languageModelPicker"
                                    implicitHeight: 36
                                    Layout.fillWidth: true
                                    model: LLMManager.availableModels
                                    enabled: !LLMManager.isLoading && LLMManager.availableModels.length > 0
                                    displayText: LLMManager.availableModels.length > 0 ?
                                                currentText : "No models available - download one first"
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 10

                                    SettingsButton {
                                        text: LLMManager.isLoading ? "Loading..." : "Load Model"
                                        enabled: !LLMManager.isLoading && modelCombo.currentIndex >= 0 &&
                                                 LLMManager.availableModels.length > 0
                                        onClicked: LLMManager.loadModel(modelCombo.currentText)
                                    }
                                    SettingsButton {
                                        text: "Load from file…"
                                        enabled: !LLMManager.isLoading
                                        onClicked: LLMManager.browseForModelFile()
                                    }
                                    SettingsButton {
                                        text: "Refresh"
                                        enabled: !LLMManager.isLoading
                                        onClicked: LLMManager.scanForModels()
                                    }
                                    Item { Layout.fillWidth: true }
                                    SettingsButton {
                                        text: "Open Models Folder"
                                        onClicked: Qt.openUrlExternally(LLMManager.modelsDirectoryUrl)
                                    }
                                }
                            }
                        }

                        Item { Layout.preferredHeight: 10 }
                    }
                }
            }

            // ============ Download Tab ============
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 20
                    Layout.leftMargin: tabMargin
                    Layout.rightMargin: tabMargin
                    spacing: 10
                    Text {
                        Layout.fillWidth: true
                        text: "Recommended Models"
                        font.pointSize: 12
                        font.bold: true
                        color: textColor
                    }
                    SettingsButton {
                        text: "Remove All"
                        enabled: !ModelDownloader.isDownloading && LLMManager.availableModels.length > 0
                        onClicked: removeAllLlmModelsDialog.open()
                    }
                    SettingsButton {
                        text: "Open Folder"
                        onClicked: Qt.openUrlExternally(LLMManager.modelsDirectoryUrl)
                    }
                }

                ListView {
                    id: modelListView
                    Layout.leftMargin: tabMargin
                    Layout.rightMargin: tabMargin
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: LLMManager.recommendedModels

                    delegate: Rectangle {
                        width: modelListView.width
                        height: Math.max(80, details.implicitHeight + 24)
                        color: modelListView.currentIndex === index ? selectedFill : (index % 2 === 0 ? "transparent" : panelColor)
                        border.color: modelListView.currentIndex === index ? accentColor : "transparent"
                        border.width: modelListView.currentIndex === index ? 1 : 0
                        radius: 4

                        MouseArea {
                            anchors.fill: parent
                            onClicked: modelListView.currentIndex = index
                        }

                        RowLayout {
                            id: details
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 12

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 4

                                Text {
                                    text: modelData.name
                                    font.pointSize: 11
                                    font.bold: true
                                    color: modelData.isDownloaded ? readyText : textColor
                                }
                                Text {
                                    text: modelData.description
                                    font.pixelSize: 12
                                    color: secondaryText
                                    wrapMode: Text.WordWrap
                                    Layout.fillWidth: true
                                }
                                Text {
                                    text: formatSize(modelData.size) + (modelData.isDownloaded ? "  [Downloaded]" : "")
                                    font.pixelSize: 12
                                    color: modelData.isDownloaded ? readyText : secondaryText
                                }
                            }

                            // Same affordance as the QtMeshEditor Models tab: free the disk
                            // space of a downloaded GGUF (unloads it first if it is active).
                            SettingsButton {
                                text: "Delete"
                                visible: modelData.isDownloaded
                                enabled: !ModelDownloader.isDownloading
                                onClicked: {
                                    aiSettingsDialog.pendingDeleteLlmFile = modelData.fileName
                                    aiSettingsDialog.pendingDeleteLlmName = modelData.name
                                    removeLlmModelDialog.open()
                                }
                            }
                        }
                    }

                    ScrollBar.vertical: ScrollBar { active: true }
                }

                // Download Progress
                Rectangle {
                    Layout.fillWidth: true
                    Layout.leftMargin: tabMargin
                    Layout.rightMargin: tabMargin
                    Layout.bottomMargin: 8
                    implicitHeight: ModelDownloader.isDownloading ? 76 : 48
                    color: panelColor
                    border.color: borderColor
                    border.width: 1
                    radius: 4
                    visible: ModelDownloader.isDownloading || downloadButton.enabled

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 8

                        RowLayout {
                            Layout.fillWidth: true

                            SettingsButton {
                                id: downloadButton
                                text: ModelDownloader.isDownloading ? "Cancel" : "Download Selected"
                                enabled: modelListView.currentIndex >= 0
                                onClicked: {
                                    if (ModelDownloader.isDownloading) {
                                        ModelDownloader.cancelDownload()
                                    } else {
                                        var model = LLMManager.recommendedModels[modelListView.currentIndex]
                                        var destPath = LLMManager.modelsDirectory + "/" + model.fileName
                                        ModelDownloader.startDownload(model.url, destPath, model.name)
                                    }
                                }
                            }
                            Item { Layout.fillWidth: true }
                            Text {
                                text: ModelDownloader.isDownloading ?
                                      formatSize(ModelDownloader.bytesReceived) + " / " +
                                      formatSize(ModelDownloader.bytesTotal) + " (" +
                                      formatSize(ModelDownloader.downloadSpeed) + "/s)" : ""
                                font.pixelSize: 12
                                color: textColor
                            }
                        }

                        ProgressBar {
                            Layout.fillWidth: true
                            from: 0; to: 1
                            value: ModelDownloader.downloadProgress
                            visible: ModelDownloader.isDownloading
                        }
                    }
                }
            }

            // ============ QtMeshEditor Models Tab ============
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true

                Flickable {
                    contentWidth: parent.width
                    contentHeight: qtMeshModelsCol.implicitHeight

                    ColumnLayout {
                        id: qtMeshModelsCol
                        width: parent.width - tabMargin * 2
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 12

                        Item { Layout.preferredHeight: 8 }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            Text {
                                Layout.fillWidth: true
                                text: qsTr("Video generation")
                                font.bold: true
                                color: textColor
                            }
                            SettingsButton {
                                text: qsTr("Refresh")
                                onClicked: aiSettingsDialog.videos.refresh()
                            }
                        }
                        Repeater {
                            model: aiSettingsDialog.videos.models
                            delegate: Rectangle {
                                required property var modelData
                                objectName: "videoModel-" + modelData.id
                                Layout.fillWidth: true
                                implicitHeight: videoRow.implicitHeight + 20
                                color: panelColor
                                border.color: modelData.missing.length ? borderColor : readyText
                                radius: 5
                                RowLayout {
                                    id: videoRow
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Text { text: modelData.title; font.bold: true; color: textColor }
                                        Text {
                                            text: modelData.license + (modelData.runtime ? "" : qsTr(" • Runtime missing"))
                                            color: secondaryText
                                            Layout.fillWidth: true
                                            wrapMode: Text.Wrap
                                        }
                                    }
                                    SettingsButton {
                                        text: qsTr("Folder")
                                        onClicked: aiSettingsDialog.videos.folder(modelData.id)
                                    }
                                    SettingsButton {
                                        objectName: "downloadVideo-" + modelData.id
                                        text: modelData.missing.length ? qsTr("Download %1…").arg(modelData.downloadSize) : qsTr("Installed")
                                        enabled: !!modelData.missing.length && !ModelDownloader.isDownloading
                                            && !aiSettingsDialog.videos.downloading && !AIModelCatalog.busy
                                        onClicked: videoInstall.request(modelData, false)
                                    }
                                }
                            }
                        }
                        RowLayout {
                            visible: !!aiSettingsDialog.videos.status
                            Text {
                                Layout.fillWidth: true
                                color: textColor
                                text: aiSettingsDialog.videos.status
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                            }
                            SettingsButton {
                                text: qsTr("Cancel")
                                visible: aiSettingsDialog.videos.downloading
                                onClicked: aiSettingsDialog.videos.cancel()
                            }
                        }
                        ProgressBar {
                            Layout.fillWidth: true
                            visible: aiSettingsDialog.videos.downloading
                            value: ModelDownloader.downloadProgress
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            Text {
                                Layout.fillWidth: true
                                text: qsTr("Editor models")
                                font.pointSize: 12
                                font.bold: true
                                color: textColor
                            }
                            SettingsButton {
                                text: "Refresh"
                                enabled: !AIModelCatalog.busy
                                onClicked: AIModelCatalog.refresh()
                            }
                            SettingsButton {
                                text: "Download All"
                                enabled: !AIModelCatalog.busy && !ModelDownloader.isDownloading
                                onClicked: AIModelCatalog.downloadAllModels()
                            }
                            SettingsButton {
                                text: "Remove All"
                                enabled: !AIModelCatalog.busy
                                onClicked: removeAllQtMeshModelsDialog.open()
                            }
                            SettingsButton {
                                text: "Open Folder"
                                onClicked: Qt.openUrlExternally(AIModelCatalog.modelsRootUrl())
                            }
                        }

                        ColumnLayout {
                            visible: !!aiSettingsDialog.audioLibrary
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Studio audio · Install separately with Python 3.12. Sizes exclude Python packages.")
                                color: aiSettingsDialog.textColor
                                wrapMode: Text.Wrap
                            }
                            Repeater {
                                model: aiSettingsDialog.audioLibrary?.audioPacks ?? []
                                delegate: RowLayout {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    Label {
                                        Layout.fillWidth: true
                                        color: aiSettingsDialog.textColor
                                        text: modelData.title
                                        wrapMode: Text.Wrap
                                    }
                                    SettingsButton {
                                        text: modelData.installed ? qsTr("Installed") : modelData.supported ? qsTr("Install") : qsTr("Unavailable")
                                        enabled: modelData.supported && !modelData.installed && !aiSettingsDialog.audioLibrary.downloading
                                        onClicked: aiSettingsDialog.audioLibrary.installAudio(modelData.id)
                                    }
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                text: aiSettingsDialog.audioLibrary?.status ?? ""
                                visible: !!text
                                textFormat: Text.PlainText
                                wrapMode: Text.WrapAnywhere
                                color: aiSettingsDialog.textColor
                            }
                            SettingsButton {
                                visible: aiSettingsDialog.audioLibrary?.downloading ?? false
                                text: qsTr("Cancel Studio task")
                                onClicked: aiSettingsDialog.audioLibrary.cancel()
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 74
                            color: panelColor
                            border.color: borderColor
                            border.width: 1
                            radius: 4
                            visible: AIModelCatalog.busy || AIModelCatalog.statusMessage !== ""

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 8

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text {
                                        Layout.fillWidth: true
                                        text: AIModelCatalog.busy
                                              ? "Downloading " + AIModelCatalog.activeModelName
                                              : AIModelCatalog.statusMessage
                                        color: textColor
                                        font.pointSize: 10
                                        elide: Text.ElideRight
                                    }
                                    Text {
                                        visible: ModelDownloader.isDownloading
                                        text: formatSize(ModelDownloader.bytesReceived) + " / " +
                                              formatSize(ModelDownloader.bytesTotal) + " (" +
                                              formatSize(ModelDownloader.downloadSpeed) + "/s)"
                                        font.pixelSize: 12
                                        color: secondaryText
                                    }
                                    SettingsButton {
                                        text: "Cancel"
                                        visible: AIModelCatalog.busy
                                        onClicked: ModelDownloader.cancelDownload()
                                    }
                                }

                                ProgressBar {
                                    Layout.fillWidth: true
                                    from: 0; to: 1
                                    value: ModelDownloader.downloadProgress
                                    visible: AIModelCatalog.busy
                                }
                            }
                        }

                        Repeater {
                            model: AIModelCatalog.models

                            delegate: Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: modelCardCol.implicitHeight + 20
                                color: panelColor
                                border.color: modelData.downloaded ? readyText
                                             : modelData.partial ? pendingText : borderColor
                                border.width: 1
                                radius: 4

                                ColumnLayout {
                                    id: modelCardCol
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 8

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 10

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 3

                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 8

                                                Text {
                                                    Layout.fillWidth: true
                                                    wrapMode: Text.WordWrap
                                                    text: modelData.name
                                                    color: textColor
                                                    font.pointSize: 11
                                                    font.bold: true
                                                }
                                                Rectangle {
                                                    width: statusText.implicitWidth + 14
                                                    height: 22
                                                    radius: 3
                                                    color: modelData.downloaded ? readyFill
                                                         : modelData.partial ? pendingFill : backgroundColor
                                                    border.color: modelData.downloaded ? readyText
                                                                : modelData.partial ? pendingText : borderColor
                                                    Text {
                                                        id: statusText
                                                        anchors.centerIn: parent
                                                        text: modelData.downloaded ? "Downloaded"
                                                              : modelData.partial ? "Partial"
                                                              : !modelData.available ? "Unavailable in this build" : "Not downloaded"
                                                        color: modelData.downloaded ? readyText
                                                             : modelData.partial ? pendingText : textColor
                                                        font.pixelSize: 11
                                                    }
                                                }
                                            }

                                            Text {
                                                Layout.fillWidth: true
                                                text: modelData.feature + " · " + modelData.size + " · " +
                                                      modelData.presentFiles + "/" + modelData.totalFiles + " files" +
                                                      (modelData.installedBytes > 0 ? " · " + formatSize(modelData.installedBytes) + " installed" : "")
                                                color: secondaryText
                                                font.pixelSize: 12
                                                elide: Text.ElideRight
                                            }
                                        }

                                        SettingsButton {
                                            text: modelData.available ? "Download" : "Unavailable"
                                            enabled: modelData.available && !modelData.downloaded && !AIModelCatalog.busy
                                            onClicked: AIModelCatalog.downloadModel(modelData.id)
                                            // A disabled button gives no feedback, so say WHY.
                                            ToolTip.visible: hovered && !enabled
                                            ToolTip.delay: 300
                                            ToolTip.text: !modelData.available ? modelData.buildRequirement
                                                        : modelData.downloaded ? "Already downloaded"
                                                        : "Another download is in progress"
                                        }
                                        SettingsButton {
                                            text: "Delete"
                                            enabled: (modelData.downloaded || modelData.partial) && !AIModelCatalog.busy
                                            onClicked: {
                                                aiSettingsDialog.pendingDeleteModelId = modelData.id
                                                aiSettingsDialog.pendingDeleteModelName = modelData.name
                                                removeQtMeshModelDialog.open()
                                            }
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData.description
                                        color: secondaryText
                                        font.pixelSize: 12
                                        wrapMode: Text.WordWrap
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        visible: !modelData.available
                                        text: modelData.buildRequirement
                                        color: errorText
                                        font.pixelSize: 12
                                        wrapMode: Text.WordWrap
                                    }
                                }
                            }
                        }

                        Item { Layout.preferredHeight: 10 }
                    }
                }
            }

            // ============ Settings Tab ============
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true

                Flickable {
                    contentWidth: parent.width
                    contentHeight: settingsCol.implicitHeight

                    ColumnLayout {
                        id: settingsCol
                        width: parent.width - tabMargin * 2
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 15

                        Item { Layout.preferredHeight: 8 }

                        GroupBox {
                            Layout.fillWidth: true
                            title: qsTr("Meshy · Image to 3D")

                            ColumnLayout {
                                width: parent.width
                                Text {
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    color: aiSettingsDialog.textColor
                                    text: MeshGenController.meshyEnvironment
                                        ? qsTr("Using MESHY_API_KEY. It takes precedence over a saved key.")
                                        : MeshGenController.meshyLegacy
                                            ? qsTr("Your old key is stored unencrypted. Move it to the OS credential store or remove it.")
                                            : qsTr("Meshy uploads images and spends account credits. Save your API key in the OS credential store or set MESHY_API_KEY.")
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    TextField {
                                        id: meshyKey
                                        objectName: "meshyKeyInput"
                                        Layout.fillWidth: true
                                        visible: !MeshGenController.meshyEnvironment
                                        echoMode: TextInput.Password
                                        placeholderText: MeshGenController.meshySaved
                                            ? qsTr("Key saved · enter a replacement") : qsTr("Meshy API key")
                                        color: aiSettingsDialog.textColor
                                        placeholderTextColor: secondaryText
                                        background: Rectangle {
                                            radius: 5
                                            color: panelColor
                                            border.color: meshyKey.activeFocus ? accentColor : borderColor
                                        }
                                    }
                                    SettingsButton {
                                        visible: meshyKey.visible
                                        text: qsTr("Save key")
                                        enabled: meshyKey.text.trim().length > 0
                                        onClicked: {
                                            meshyError.visible = !MeshGenController.saveMeshyKey(meshyKey.text)
                                            meshyKey.clear()
                                        }
                                    }
                                    SettingsButton {
                                        visible: MeshGenController.meshyLegacy && !MeshGenController.meshyEnvironment
                                        text: qsTr("Move to OS storage")
                                        onClicked: meshyError.visible = !MeshGenController.migrateMeshyKey()
                                    }
                                    SettingsButton {
                                        visible: MeshGenController.meshySaved
                                        text: qsTr("Remove saved key")
                                        onClicked: {
                                            meshyError.visible = !MeshGenController.saveMeshyKey("")
                                            meshyKey.clear()
                                        }
                                    }
                                }
                                Text {
                                    id: meshyError
                                    visible: false
                                    color: aiSettingsDialog.errorText
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    text: qsTr("Could not update the credential store. Unlock it or use MESHY_API_KEY. Linux requires secret-tool.")
                                }
                            }
                        }

                        GroupBox {
                            Layout.fillWidth: true
                            title: qsTr("Rodin · Image to 3D")

                            ColumnLayout {
                                width: parent.width
                                Text {
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    color: aiSettingsDialog.textColor
                                    text: MeshGenController.rodinEnvironment
                                        ? (MeshGenController.rodinPersonal
                                            ? qsTr("RODIN_API_KEY overrides the saved key. Each upload may spend personal credits.")
                                            : qsTr("RODIN_API_KEY selects the public trial. Usage and rate limits apply."))
                                        : MeshGenController.rodinSaved
                                            ? qsTr("Personal key saved in the OS credential store. Each upload may spend credits. Remove the key to return to the public trial.")
                                            : qsTr("Public trial · No key needed. Usage and rate limits apply. Availability is not guaranteed. Save a personal key to use your own credits.")
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    TextField {
                                        id: rodinKey
                                        objectName: "rodinKeyInput"
                                        Layout.fillWidth: true
                                        visible: !MeshGenController.rodinEnvironment
                                        echoMode: TextInput.Password
                                        inputMethodHints: Qt.ImhHiddenText | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData
                                        placeholderText: MeshGenController.rodinSaved
                                            ? qsTr("Key saved · enter a replacement") : qsTr("Rodin API key")
                                        color: aiSettingsDialog.textColor
                                        placeholderTextColor: secondaryText
                                        background: Rectangle {
                                            radius: 5
                                            color: panelColor
                                            border.color: rodinKey.activeFocus ? accentColor : borderColor
                                        }
                                    }
                                    SettingsButton {
                                        objectName: "rodinSaveKey"
                                        visible: rodinKey.visible
                                        text: qsTr("Save key")
                                        enabled: rodinKey.text.trim().length > 0
                                        onClicked: {
                                            rodinError.visible = !MeshGenController.saveRodinKey(rodinKey.text)
                                            rodinKey.clear()
                                        }
                                    }
                                    SettingsButton {
                                        objectName: "rodinRemoveKey"
                                        visible: MeshGenController.rodinSaved
                                        text: qsTr("Remove saved key")
                                        onClicked: {
                                            rodinError.visible = !MeshGenController.saveRodinKey("")
                                            rodinKey.clear()
                                        }
                                    }
                                }
                                Text {
                                    id: rodinError
                                    visible: false
                                    color: aiSettingsDialog.errorText
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    text: qsTr("Could not update the personal key. Check the key and unlock the OS credential store, or use RODIN_API_KEY. Linux requires secret-tool.")
                                }
                            }
                        }

                        GroupBox {
                            Layout.fillWidth: true
                            title: "Inference Settings"

                            GridLayout {
                                anchors.fill: parent
                                columns: 2
                                columnSpacing: 15
                                rowSpacing: 10

                                Text { text: "Context Size:"; color: textColor }
                                SpinBox {
                                    from: 512; to: 32768; stepSize: 512
                                    value: LLMManager.contextSize
                                    onValueModified: LLMManager.contextSize = value
                                    editable: true
                                }

                                Text { text: "Max Output Tokens:"; color: textColor }
                                SpinBox {
                                    from: 64; to: 8192; stepSize: 64
                                    value: LLMManager.maxTokens
                                    onValueModified: LLMManager.maxTokens = value
                                    editable: true
                                }

                                Text { text: "Temperature:"; color: textColor }
                                RowLayout {
                                    Slider {
                                        id: tempSlider
                                        from: 0; to: 2; stepSize: 0.1
                                        value: LLMManager.temperature
                                        onMoved: LLMManager.temperature = value
                                        Layout.fillWidth: true
                                    }
                                    Text {
                                        text: tempSlider.value.toFixed(1)
                                        color: textColor
                                        Layout.minimumWidth: 30
                                    }
                                }

                                Text { text: "GPU Layers:"; color: textColor }
                                SpinBox {
                                    from: 0; to: 999
                                    value: LLMManager.gpuLayers
                                    onValueModified: LLMManager.gpuLayers = value
                                    editable: true
                                    textFromValue: function(value) {
                                        return value === 0 ? "CPU only" : value.toString()
                                    }
                                }
                            }
                        }

                        GroupBox {
                            Layout.fillWidth: true
                            title: "ONNX Models"
                            visible: OnnxRuntimeSettings.onnxAvailable

                            ColumnLayout {
                                anchors.fill: parent
                                spacing: 8

                                CheckBox {
                                    id: onnxGpuCheckBox
                                    text: "Prefer GPU for ONNX models (when available)"
                                    checked: OnnxRuntimeSettings.preferGpu
                                    onCheckedChanged: OnnxRuntimeSettings.preferGpu = checked

                                    contentItem: Text {
                                        text: onnxGpuCheckBox.text
                                        color: textColor
                                        leftPadding: onnxGpuCheckBox.indicator.width + onnxGpuCheckBox.spacing
                                        verticalAlignment: Text.AlignVCenter
                                        wrapMode: Text.WordWrap
                                        Layout.fillWidth: true
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: OnnxRuntimeSettings.gpuProviderNote
                                    font.pixelSize: 12
                                    color: OnnxRuntimeSettings.gpuProviderReady ? readyText
                                          : (OnnxRuntimeSettings.preferGpu ? pendingText : secondaryText)
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        GroupBox {
                            Layout.fillWidth: true
                            title: "Models Directory"

                            RowLayout {
                                anchors.fill: parent
                                spacing: 10

                                TextField {
                                    Layout.fillWidth: true
                                    text: LLMManager.modelsDirectory
                                    readOnly: true
                                }
                                SettingsButton {
                                    text: "Browse..."
                                    onClicked: LLMManager.browseForModelsDirectory()
                                }
                            }
                        }

                        GroupBox {
                            Layout.fillWidth: true
                            title: "Loading"

                            ColumnLayout {
                                anchors.fill: parent
                                spacing: 10

                                CheckBox {
                                    id: autoLoadCheckBox
                                    text: "Load the last model when the AI Chat opens"
                                    checked: LLMManager.autoLoadModel
                                    onCheckedChanged: LLMManager.autoLoadModel = checked

                                    contentItem: Text {
                                        text: autoLoadCheckBox.text
                                        color: textColor
                                        leftPadding: autoLoadCheckBox.indicator.width + autoLoadCheckBox.spacing
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    text: "No model is loaded when the app starts, so the AI uses no memory until you open the chat. Switch or unload models from the chat header."
                                    font.pixelSize: 12
                                    color: secondaryText
                                }

                                Text {
                                    visible: LLMManager.lastModelName !== ""
                                    text: "Last model: " + LLMManager.lastModelName
                                    font.pixelSize: 12
                                    color: secondaryText
                                }
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: "Note: LLM settings take effect when loading a new model. ONNX GPU preference applies to newly created ONNX sessions."
                            font.pixelSize: 12
                            font.italic: true
                            color: secondaryText
                            wrapMode: Text.WordWrap
                        }

                        Item { Layout.preferredHeight: 10 }
                    }
                }
            }

            // ============ Image Models Tab ============
            ScrollView {
                visible: MaterialEditorQML.stableDiffusionEnabled
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true

                Flickable {
                    contentWidth: parent.width
                    contentHeight: sdCol.implicitHeight

                    ColumnLayout {
                        id: sdCol
                        width: parent.width - tabMargin * 2
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 15

                        Item { Layout.preferredHeight: 8 }

                        ModelStatus {
                            manager: SDManager
                            message: loading ? "Loading SD model…"
                                : ready ? "SD Model loaded: " + manager.currentModelName : "No SD model loaded"
                        }

                        GroupBox {
                            Layout.fillWidth: true
                            title: "Available Image Models"

                            ColumnLayout {
                                anchors.fill: parent
                                spacing: 10

                                ThemedComboBox {
                                    id: sdModelCombo
                                    objectName: "imageModelPicker"
                                    implicitHeight: 36
                                    Layout.fillWidth: true
                                    model: SDManager.availableModels
                                    enabled: !SDManager.isLoading && SDManager.availableModels.length > 0
                                    displayText: SDManager.availableModels.length > 0 ?
                                                currentText : "No SD models available - download one first"
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 10

                                    SettingsButton {
                                        text: SDManager.isLoading ? "Loading..." : "Load Model"
                                        enabled: !SDManager.isLoading && sdModelCombo.currentIndex >= 0 &&
                                                 SDManager.availableModels.length > 0
                                        onClicked: SDManager.loadModel(sdModelCombo.currentText)
                                    }
                                    SettingsButton {
                                        text: "Refresh"
                                        enabled: !SDManager.isLoading
                                        onClicked: SDManager.scanForModels()
                                    }
                                    Item { Layout.fillWidth: true }
                                    SettingsButton {
                                        text: "Open Folder"
                                        onClicked: Qt.openUrlExternally("file://" + SDManager.modelsDirectory)
                                    }
                                }
                            }
                        }

                        // Recommended image models
                        Text {
                            text: "Recommended Image Models"
                            font.pointSize: 12
                            font.bold: true
                            color: textColor
                        }

                        ListView {
                            id: sdModelListView
                            Layout.fillWidth: true
                            Layout.preferredHeight: Math.max(contentHeight, 160)
                            clip: true
                            model: SDManager.recommendedModels

                            delegate: Rectangle {
                                width: sdModelListView.width
                                height: Math.max(80, details.implicitHeight + 24)
                                color: sdModelListView.currentIndex === index ? selectedFill : (index % 2 === 0 ? "transparent" : panelColor)
                                border.color: sdModelListView.currentIndex === index ? accentColor : "transparent"
                                border.width: sdModelListView.currentIndex === index ? 1 : 0
                                radius: 4

                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: sdModelListView.currentIndex = index
                                }

                                RowLayout {
                                    id: details
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 12

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 4

                                        Text {
                                            text: modelData.name
                                            font.pointSize: 11
                                            font.bold: true
                                            color: modelData.isDownloaded ? readyText : textColor
                                        }
                                        Text {
                                            text: modelData.description
                                            font.pixelSize: 12
                                            color: secondaryText
                                            wrapMode: Text.WordWrap
                                            Layout.fillWidth: true
                                        }
                                        Text {
                                            text: formatSize(modelData.size) + (modelData.isDownloaded ? "  [Downloaded]" : "")
                                            font.pixelSize: 12
                                            color: modelData.isDownloaded ? readyText : secondaryText
                                        }
                                    }
                                }
                            }

                            ScrollBar.vertical: ScrollBar { active: true }
                        }

                        // Download button
                        Rectangle {
                            Layout.fillWidth: true
                            height: 80
                            color: panelColor
                            border.color: borderColor
                            border.width: 1
                            radius: 4

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 8

                                RowLayout {
                                    Layout.fillWidth: true

                                    SettingsButton {
                                        id: sdDownloadButton
                                        text: ModelDownloader.isDownloading ? "Cancel" : "Download Selected"
                                        enabled: sdModelListView.currentIndex >= 0
                                        onClicked: {
                                            if (ModelDownloader.isDownloading) {
                                                ModelDownloader.cancelDownload()
                                            } else {
                                                var model = SDManager.recommendedModels[sdModelListView.currentIndex]
                                                var destPath = SDManager.modelsDirectory + "/" + model.fileName
                                                ModelDownloader.startDownload(model.url, destPath, model.name)
                                            }
                                        }
                                    }
                                    Item { Layout.fillWidth: true }
                                    Text {
                                        text: ModelDownloader.isDownloading ?
                                              formatSize(ModelDownloader.bytesReceived) + " / " +
                                              formatSize(ModelDownloader.bytesTotal) + " (" +
                                              formatSize(ModelDownloader.downloadSpeed) + "/s)" : ""
                                        font.pixelSize: 12
                                        color: textColor
                                    }
                                }

                                ProgressBar {
                                    Layout.fillWidth: true
                                    from: 0; to: 1
                                    value: ModelDownloader.downloadProgress
                                    visible: ModelDownloader.isDownloading
                                }
                            }
                        }

                        // SD Generation Settings
                        GroupBox {
                            Layout.fillWidth: true
                            title: "Generation Settings"

                            GridLayout {
                                anchors.fill: parent
                                columns: 2
                                columnSpacing: 15
                                rowSpacing: 10

                                Text { text: "Steps:"; color: textColor }
                                SpinBox {
                                    from: 1; to: 100
                                    value: SDManager.steps
                                    onValueModified: SDManager.steps = value
                                    editable: true
                                }

                                // A guidance-distilled FLUX.2 model IGNORES
                                // the Steps and CFG Scale controls above (it
                                // pins cfg 1.0 and takes its own step count),
                                // so without this row the visible Steps box
                                // looks editable but does nothing for klein.
                                Text {
                                    text: "FLUX.2 Steps:"; color: textColor
                                }
                                RowLayout {
                                    SpinBox {
                                        from: 4; to: 20
                                        value: SDManager.flux2Steps
                                        onValueModified: SDManager.flux2Steps = value
                                        editable: true
                                    }
                                    Text {
                                        text: "distilled model; 8 resolves hands, 12+ invents extra objects"
                                        color: secondaryText
                                        font.pixelSize: 10
                                        wrapMode: Text.Wrap
                                        Layout.fillWidth: true
                                    }
                                }

                                // FLUX.3 Image Klein runs in the helper process
                                // and, like FLUX.2, ignores the Steps/CFG above.
                                Text {
                                    text: "FLUX.3 Steps:"; color: textColor
                                }
                                RowLayout {
                                    SpinBox {
                                        from: 8; to: 30
                                        value: SDManager.flux3Steps
                                        onValueModified: SDManager.flux3Steps = value
                                        editable: true
                                    }
                                    Text {
                                        text: "distilled model; 16 is the documented default"
                                        color: secondaryText
                                        font.pixelSize: 10
                                        wrapMode: Text.Wrap
                                        Layout.fillWidth: true
                                    }
                                }

                                Text { text: "CFG Scale:"; color: textColor }
                                RowLayout {
                                    Slider {
                                        id: cfgSlider
                                        from: 1; to: 20; stepSize: 0.5
                                        value: SDManager.cfgScale
                                        onMoved: SDManager.cfgScale = value
                                        Layout.fillWidth: true
                                    }
                                    Text {
                                        text: cfgSlider.value.toFixed(1)
                                        color: textColor
                                        Layout.minimumWidth: 30
                                    }
                                }

                                Text { text: "Negative Prompt:"; color: textColor }
                                TextField {
                                    Layout.fillWidth: true
                                    text: SDManager.negativePrompt
                                    placeholderText: "blurry, low quality..."
                                    onTextEdited: SDManager.negativePrompt = text
                                }
                            }
                        }

                        Item { Layout.preferredHeight: 10 }
                    }
                }
            }
        }
    }

    Dialog {
        id: removeLlmModelDialog
        title: "Delete Model File"
        modal: true
        anchors.centerIn: parent
        standardButtons: Dialog.Yes | Dialog.No
        onAccepted: LLMManager.deleteModelFile(aiSettingsDialog.pendingDeleteLlmFile)

        Text {
            width: 360
            text: "Delete " + aiSettingsDialog.pendingDeleteLlmName + " (" + aiSettingsDialog.pendingDeleteLlmFile + ") from the models folder? It is unloaded first if it is the active model."
            color: textColor
            wrapMode: Text.WordWrap
        }
    }

    Dialog {
        id: removeAllLlmModelsDialog
        title: "Remove All LLM Files"
        modal: true
        anchors.centerIn: parent
        standardButtons: Dialog.Yes | Dialog.No
        onAccepted: LLMManager.deleteAllModelFiles()

        Text {
            width: 360
            text: "Remove every downloaded GGUF model (" + LLMManager.availableModels.length + " file(s)) from the models folder? The active model is unloaded first."
            color: textColor
            wrapMode: Text.WordWrap
        }
    }

    Dialog {
        id: removeQtMeshModelDialog
        title: "Delete Model Files"
        modal: true
        anchors.centerIn: parent
        standardButtons: Dialog.Yes | Dialog.No
        onAccepted: AIModelCatalog.deleteModel(aiSettingsDialog.pendingDeleteModelId)

        Text {
            width: 360
            text: "Delete downloaded files for " + aiSettingsDialog.pendingDeleteModelName + "?"
            color: textColor
            wrapMode: Text.WordWrap
        }
    }

    Dialog {
        id: removeAllQtMeshModelsDialog
        title: "Remove All Model Files"
        modal: true
        anchors.centerIn: parent
        standardButtons: Dialog.Yes | Dialog.No
        onAccepted: AIModelCatalog.deleteAllModels()

        Text {
            width: 360
            text: "Remove all downloaded QtMesh Editor model files?"
            color: textColor
            wrapMode: Text.WordWrap
        }
    }

    footer: Rectangle {
        height: 50
        color: panelColor
        radius: 8

        Rectangle {
            anchors.top: parent.top
            width: parent.width
            height: 1
            color: borderColor
        }

        RowLayout {
            anchors.fill: parent
            anchors.margins: 10

            Item { Layout.fillWidth: true }

            SettingsButton {
                text: "Close"
                onClicked: aiSettingsDialog.accept()
            }
        }
    }


    // Connections for download completion
    Connections {
        target: ModelDownloader
        function onDownloadCompleted(modelName, filePath) {
            LLMManager.scanForModels()
            if (MaterialEditorQML.stableDiffusionEnabled) {
                SDManager.scanForModels()
            }
        }
    }

    // Helper function
    function formatSize(bytes) {
        if (bytes < 1024) return bytes + " B"
        if (bytes < 1024 * 1024) return (bytes / 1024).toFixed(1) + " KB"
        if (bytes < 1024 * 1024 * 1024) return (bytes / (1024 * 1024)).toFixed(1) + " MB"
        return (bytes / (1024 * 1024 * 1024)).toFixed(2) + " GB"
    }
}
