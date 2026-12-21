import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import WelcomeScreen 1.0

Window {
    id: form
    objectName: "editorFeedback"
    title: qsTr("Send feedback")
    flags: Qt.Dialog
    width: 550; height: 535
    minimumWidth: 490; minimumHeight: 490
    SystemPalette { id: colors }
    color: colors.window
    property int choice: -1
    required property bool anonymous
    required property string initialType
    required property string initialMessage
    required property bool initialDiagnostics
    required property bool initialContact
    required property url website
    property string failure
    readonly property bool signedIn: WelcomeScreenController.accountState === "signedIn"
    readonly property var types: ["bug", "feature_request", "general", "import_problem", "export_problem"]
    readonly property string feedbackType: types[category.currentIndex] ?? "general"
    readonly property string rating: ["","great","okay","problem"][quality.currentIndex] ?? ""
    readonly property string message: body.text.trim()
    readonly property bool includeDiagnostics: diagnostics.checked
    readonly property bool contactAllowed: contact.checked
    Shortcut { sequences: [StandardKey.Cancel]; onActivated: form.close() }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 18
        spacing: 9
        RowLayout {
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: form.signedIn ? qsTr("Sending as %1").arg(WelcomeScreenController.accountName)
                    : form.anonymous ? qsTr("Sending anonymously. Sign in if you’d like a reply.")
                    : qsTr("Sign in or enable anonymous usage data in Preferences to send feedback.")
            }
            Button { visible: !form.signedIn; text: qsTr("Sign in"); onClicked: WelcomeScreenController.signInWithQtMeshId() }
        }
        RowLayout {
            ThemedComboBox {
                id: category
                Layout.fillWidth: true
                model: [qsTr("Bug report"), qsTr("Feature request"), qsTr("General feedback"),
                        qsTr("Import problem"), qsTr("Export problem")]
                currentIndex: Math.max(0, form.types.indexOf(form.initialType))
            }
            ThemedComboBox {
                id: quality
                model: [qsTr("No rating"), qsTr("Great"), qsTr("Okay"), qsTr("Problem")]
            }
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            TextArea {
                id: body
                objectName: "feedbackMessageEdit"
                text: form.initialMessage
                placeholderText: qsTr("What happened, and what did you expect?")
                wrapMode: TextEdit.Wrap
                textFormat: TextEdit.PlainText
                selectByMouse: true
            }
        }
        Label { text: qsTr("%1 of 4000 characters").arg(body.length); Layout.alignment: Qt.AlignRight }
        CheckBox { id: diagnostics; checked: form.initialDiagnostics; text: qsTr("Include anonymous diagnostics") }
        Label { text: qsTr("Includes version, OS, locale, and recent non-sensitive events.") }
        CheckBox { id: contact; checked: form.initialContact; text: qsTr("Allow the QtMesh team to contact me about this feedback") }
        Label { text: form.failure; visible: !!text; wrapMode: Text.Wrap; Layout.fillWidth: true; textFormat: Text.PlainText }
        RowLayout {
            Button { visible: !!form.failure; text: qsTr("Open website"); onClicked: Qt.openUrlExternally(form.website) }
            Button { visible: !!form.failure; text: qsTr("Copy message"); onClicked: { body.selectAll(); body.copy() } }
            Item { Layout.fillWidth: true }
            Button { text: qsTr("Cancel"); onClicked: { form.choice = -1; form.close() } }
            Button {
                text: qsTr("Send")
                enabled: (form.signedIn || form.anonymous) && !!form.message && body.length <= 4000
                onClicked: { form.choice = 0; form.close() }
            }
        }
    }
}
