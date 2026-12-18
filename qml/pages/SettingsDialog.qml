import QtQuick 2.0
import Sailfish.Silica 1.0

Dialog {
    id: dialog

    readonly property string chainId: "btc"
    readonly property string proxyType: typeBox.currentIndex === 1 ? "http" : "socks5"
    readonly property string problem: tracker.settingsProblem(chainId, serverField.text, proxySwitch.checked,
                                                              proxyType, hostField.text, portField.text)

    canAccept: problem === ""

    readonly property var intervals: [0, 5, 15, 30, 60]

    onAccepted: {
        tracker.saveSettings(chainId, serverField.text, proxySwitch.checked, proxyType,
                             hostField.text, portField.text)
        tracker.setRefreshMinutes(intervals[intervalBox.currentIndex])
        tracker.lockWhenLeaving = lockSwitch.checked
        tracker.setCurrency(tracker.currencies[currencyBox.currentIndex].code)
    }

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: column.height + Theme.paddingLarge

        Column {
            id: column
            width: parent.width

            DialogHeader {
                acceptText: qsTr("Save")
                title: qsTr("Settings")
            }

            SectionHeader { text: qsTr("Values") }

            ComboBox {
                id: currencyBox
                label: qsTr("Currency")
                currentIndex: tracker.currency === "USD" ? 1 : 0
                menu: ContextMenu {
                    MenuItem { text: qsTr("Euro (EUR)") }
                    MenuItem { text: qsTr("US dollar (USD)") }
                }
            }

            ComboBox {
                id: intervalBox
                label: qsTr("Refresh every")
                description: qsTr("Also while the app is in the background, but only after you have entered the PIN.")
                currentIndex: Math.max(0, dialog.intervals.indexOf(tracker.refreshMinutes))
                menu: ContextMenu {
                    MenuItem { text: qsTr("Never (off)") }
                    MenuItem { text: qsTr("5 minutes") }
                    MenuItem { text: qsTr("15 minutes") }
                    MenuItem { text: qsTr("30 minutes") }
                    MenuItem { text: qsTr("1 hour") }
                }
            }

            SectionHeader { text: qsTr("Security") }

            TextSwitch {
                id: lockSwitch
                text: qsTr("Lock when leaving the foreground")
                description: qsTr("Off: the app locks only when it is closed or you pick Lock, so the cover keeps showing the totals. On: it locks as soon as you leave it; the cover then cannot show totals and background refresh stops until you enter the PIN.")
                checked: tracker.lockWhenLeaving
            }

            SectionHeader { text: qsTr("Server") }

            TextField {
                id: serverField
                width: parent.width
                label: qsTr("Esplora API address")
                placeholderText: tracker.defaultBaseUrl(dialog.chainId)
                text: tracker.baseUrl(dialog.chainId)
                inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                errorHighlight: text.trim() !== "" && dialog.problem !== "" && !proxyProblem
                readonly property bool proxyProblem: proxySwitch.checked && (hostField.errorHighlight || portField.errorHighlight)
                EnterKey.iconSource: "image://theme/icon-m-enter-close"
                EnterKey.onClicked: focus = false
            }

            Row {
                x: Theme.horizontalPageMargin
                spacing: Theme.paddingLarge
                Button {
                    text: qsTr("Default")
                    preferredWidth: Theme.buttonWidthSmall
                    onClicked: serverField.text = ""
                }
                Button {
                    text: qsTr("mempool.space onion")
                    preferredWidth: Theme.buttonWidthMedium
                    onClicked: {
                        serverField.text = tracker.onionPresetBase()
                        if (!proxySwitch.checked)
                            torPreset()
                    }
                }
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                text: qsTr("The server sees all your addresses together. Use your own server or Tor for privacy.")
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
            }

            SectionHeader { text: qsTr("Proxy") }

            TextSwitch {
                id: proxySwitch
                text: qsTr("Use a proxy for all requests")
                description: qsTr("Fails closed: if the proxy is unreachable, nothing is sent directly.")
                checked: tracker.proxyEnabled()
            }

            ComboBox {
                id: typeBox
                visible: proxySwitch.checked
                label: qsTr("Type")
                currentIndex: tracker.proxyType() === "http" ? 1 : 0
                menu: ContextMenu {
                    MenuItem { text: "SOCKS5" }
                    MenuItem { text: "HTTP" }
                }
            }

            TextField {
                id: hostField
                width: parent.width
                visible: proxySwitch.checked
                label: qsTr("Proxy host")
                placeholderText: label
                text: tracker.proxyHost()
                inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                errorHighlight: proxySwitch.checked && dialog.problem === qsTr("Enter the proxy host name or IP address")
                EnterKey.iconSource: "image://theme/icon-m-enter-next"
                EnterKey.onClicked: portField.focus = true
            }

            TextField {
                id: portField
                width: parent.width
                visible: proxySwitch.checked
                label: qsTr("Proxy port")
                placeholderText: label
                text: tracker.proxyPort()
                inputMethodHints: Qt.ImhDigitsOnly
                errorHighlight: proxySwitch.checked && dialog.problem === qsTr("Enter a proxy port from 1 to 65535")
                EnterKey.iconSource: "image://theme/icon-m-enter-close"
                EnterKey.onClicked: focus = false
            }

            Button {
                x: Theme.horizontalPageMargin
                visible: proxySwitch.checked
                text: qsTr("Tor preset (SOCKS5 127.0.0.1:9050)")
                onClicked: dialog.torPreset()
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: proxySwitch.checked
                text: qsTr("With SOCKS5 every request gets its own random login, so Tor uses a separate circuit for each address.")
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: dialog.problem !== ""
                text: dialog.problem
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeSmall
                color: "#ef5350"
            }
        }

        VerticalScrollDecorator { }
    }

    function torPreset() {
        proxySwitch.checked = true
        typeBox.currentIndex = 0
        hostField.text = "127.0.0.1"
        portField.text = "9050"
    }
}
