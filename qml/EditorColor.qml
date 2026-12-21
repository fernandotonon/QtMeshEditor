import QtQuick.Dialogs

ColorDialog {
    required property bool alpha
    options: alpha ? ColorDialog.ShowAlphaChannel : 0
}
