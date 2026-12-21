import QtQuick
import QtQuick.Dialogs

FileDialog {
    required property bool saving
    required property bool multiple
    property int preferredFilter: 0
    Component.onCompleted: if (preferredFilter > 0) selectedNameFilter.index = preferredFilter
    readonly property int filterIndex: selectedNameFilter.index
    fileMode: saving ? FileDialog.SaveFile : multiple ? FileDialog.OpenFiles : FileDialog.OpenFile
}
