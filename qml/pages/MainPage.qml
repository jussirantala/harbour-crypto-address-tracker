import QtQuick 2.0
import Sailfish.Silica 1.0
import "../js/format.js" as F

Page {
    id: page

    allowedOrientations: Orientation.All

    // refresh once after the PIN; then the timer in the tracker takes over
    Component.onCompleted: tracker.refresh()

    SilicaListView {
        id: list
        anchors.fill: parent
        model: tracker.entries
        currentIndex: -1

        PullDownMenu {
            busy: tracker.busy
            MenuItem {
                text: qsTr("Lock")
                onClicked: tracker.lock()
            }
            MenuItem {
                text: qsTr("Change PIN")
                onClicked: pageStack.push(Qt.resolvedUrl("ChangePinPage.qml"))
            }
            MenuItem {
                text: qsTr("Settings")
                onClicked: pageStack.push(Qt.resolvedUrl("SettingsDialog.qml"))
            }
            MenuItem {
                text: qsTr("Add address")
                onClicked: pageStack.push(Qt.resolvedUrl("AddressDialog.qml"))
            }
            MenuItem {
                text: qsTr("Refresh")
                enabled: !tracker.busy
                onClicked: tracker.refresh()
            }
        }

        header: Column {
            width: list.width
            spacing: Theme.paddingSmall

            PageHeader {
                title: qsTr("Crypto Address Tracker")
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: tracker.entries.length > 0
                text: tracker.totalsText !== "" ? tracker.totalsText : "–"
                font.pixelSize: Theme.fontSizeExtraLarge
                color: Theme.highlightColor
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: Theme.fontSizeMedium
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: tracker.entries.length > 0
                text: tracker.totalFiatText !== "" ? tracker.totalFiatText : (tracker.priceError !== "" ? qsTr("%1 price unavailable").arg(tracker.currency) : "")
                font.pixelSize: Theme.fontSizeLarge
                color: Theme.primaryColor
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: tracker.entries.length > 0 && !tracker.busy && tracker.incompleteCount > 0
                text: qsTr("Incomplete: %n address(es) could not be loaded, totals leave them out", "", tracker.incompleteCount)
                font.pixelSize: Theme.fontSizeSmall
                color: "#ef5350"
                wrapMode: Text.Wrap
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: tracker.entries.length > 0
                text: tracker.busy ? qsTr("Refreshing…")
                      : tracker.lastRefresh > 0 ? qsTr("Last refresh %1").arg(F.timeText(tracker.lastRefresh)) : ""
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
            }
            Item { width: 1; height: Theme.paddingLarge }
        }

        delegate: ListItem {
            id: item
            width: list.width
            contentHeight: info.height + 2 * Theme.paddingMedium
            menu: contextMenu
            onClicked: pageStack.push(Qt.resolvedUrl("HistoryPage.qml"),
                                      { chain: modelData.chain, address: modelData.address, label: modelData.label })

            function remove() {
                remorseAction(qsTr("Removing"), function() { tracker.removeAt(index) })
            }

            Column {
                id: info
                anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter
                          leftMargin: Theme.horizontalPageMargin; rightMargin: Theme.horizontalPageMargin }

                Row {
                    width: parent.width
                    spacing: Theme.paddingMedium
                    Label {
                        id: nameLabel
                        width: parent.width - amountLabel.width - parent.spacing
                        text: modelData.label !== "" ? modelData.label : F.shortAddress(modelData.address)
                        truncationMode: TruncationMode.Fade
                        color: item.highlighted ? Theme.highlightColor : Theme.primaryColor
                    }
                    Label {
                        id: amountLabel
                        text: modelData.failed ? "!" : modelData.loading ? "…" : modelData.confirmedText + " " + modelData.symbol
                        color: modelData.failed ? "#ef5350" : item.highlighted ? Theme.highlightColor : Theme.primaryColor
                    }
                }
                Row {
                    width: parent.width
                    spacing: Theme.paddingMedium
                    Label {
                        width: parent.width - fiatLabel.width - parent.spacing
                        text: modelData.label !== "" ? F.shortAddress(modelData.address) : ""
                        visible: modelData.label !== ""
                        truncationMode: TruncationMode.Fade
                        font.pixelSize: Theme.fontSizeExtraSmall
                        color: Theme.secondaryColor
                    }
                    Label {
                        id: fiatLabel
                        text: modelData.fiatText
                        font.pixelSize: Theme.fontSizeSmall
                        color: Theme.secondaryColor
                    }
                }
                Label {
                    width: parent.width
                    visible: modelData.pendingText !== ""
                    text: qsTr("Pending %1 %2").arg(modelData.pendingText).arg(modelData.symbol)
                    font.pixelSize: Theme.fontSizeExtraSmall
                    color: Theme.secondaryHighlightColor
                }
                Label {
                    width: parent.width
                    visible: modelData.failed
                    text: modelData.error
                    wrapMode: Text.Wrap
                    font.pixelSize: Theme.fontSizeExtraSmall
                    color: "#ef5350"
                }
            }

            Component {
                id: contextMenu
                ContextMenu {
                    MenuItem {
                        text: qsTr("Edit label")
                        onClicked: pageStack.push(Qt.resolvedUrl("AddressDialog.qml"),
                                                  { editIndex: index, chain: modelData.chain,
                                                    address: modelData.address, label: modelData.label })
                    }
                    MenuItem {
                        text: qsTr("Remove")
                        onClicked: item.remove()
                    }
                }
            }
        }

        ViewPlaceholder {
            enabled: list.count === 0
            text: qsTr("No addresses")
            hintText: qsTr("Pull down to add an address to watch")
        }

        VerticalScrollDecorator { }
    }
}
