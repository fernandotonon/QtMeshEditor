import QtQuick
import QtQuick.Controls.Basic

Dialog {
    id: dialog
    objectName: "videoInstallDialog"
    property var packageInfo: null
    property bool generateAfter: false
    function request(info, generate) {
        packageInfo = info
        generateAfter = generate
        open()
    }
    EditorPalette { id: colors }
    title: qsTr("Download %1?").arg(packageInfo?.title ?? "")
    anchors.centerIn: parent
    width: Math.min(480, parent.width - 32)
    modal: true
    standardButtons: Dialog.Ok | Dialog.Cancel
    contentItem: Label {
        text: qsTr("Download up to %1 from Hugging Face? Files are verified with SHA-256. Allow additional space for rendering.").arg(dialog.packageInfo?.downloadSize ?? "")
            + (dialog.packageInfo && dialog.packageInfo.id !== "wan2.2-5b"
                ? "\n" + qsTr("Experimental. Check memory requirements and model terms before downloading.") : "")
            + "\n\n" + qsTr("License: %1").arg(dialog.packageInfo?.license ?? "")
            + "\n" + qsTr("Folder: %1").arg(dialog.packageInfo?.directory ?? "")
            + (dialog.generateAfter ? "\n\n" + qsTr("The take will start once installed if this shot is still open and unchanged.") : "")
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: colors.text
    }
    background: Rectangle { color: colors.window; border.color: colors.mid; radius: 6 }
}
