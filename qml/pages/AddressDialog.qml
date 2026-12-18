import QtQuick 2.0
import Sailfish.Silica 1.0

// Add an address, or (editIndex >= 0) edit the label of an existing one.
Dialog {
    id: dialog

    property int editIndex: -1
    property string chain: "btc"
    property string address: ""
    property string label: ""

    readonly property bool editing: editIndex >= 0
    readonly property string problem: editing || addressField.text.trim() === ""
                                      ? "" : tracker.addressProblem(chain, addressField.text)

    canAccept: editing || (addressField.text.trim() !== "" && problem === "")

    onAccepted: {
        if (editing)
            tracker.setLabel(editIndex, labelField.text)
        else
            tracker.addAddress(chain, addressField.text, labelField.text)
    }

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: column.height

        Column {
            id: column
            width: parent.width

            DialogHeader {
                acceptText: dialog.editing ? qsTr("Save") : qsTr("Add")
                title: dialog.editing ? qsTr("Edit label") : qsTr("Add address")
            }

            TextArea {
                id: addressField
                width: parent.width
                label: dialog.problem !== "" ? dialog.problem : qsTr("Bitcoin address")
                placeholderText: qsTr("Bitcoin address")
                text: dialog.address
                readOnly: dialog.editing
                errorHighlight: dialog.problem !== ""
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData
                font.pixelSize: Theme.fontSizeSmall
                EnterKey.iconSource: "image://theme/icon-m-enter-next"
                EnterKey.onClicked: labelField.focus = true
                Component.onCompleted: if (!dialog.editing) forceActiveFocus()
            }

            TextField {
                id: labelField
                width: parent.width
                label: qsTr("Label (optional)")
                placeholderText: label
                text: dialog.label
                inputMethodHints: Qt.ImhNoPredictiveText
                EnterKey.iconSource: "image://theme/icon-m-enter-accept"
                EnterKey.onClicked: if (dialog.canAccept) dialog.accept()
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                text: qsTr("Watch-only: only the public address is stored. Never enter a private key or seed phrase.")
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
            }
        }

        VerticalScrollDecorator { }
    }
}
