import QtQuick 2.0
import Sailfish.Silica 1.0
import "../js/format.js" as F

// Transaction history of one address. The data lives in the tracker, in memory only, and is
// dropped when this page goes away or the app locks.
Page {
    id: page

    property string chain
    property string address
    property string label

    // balance, pending and fiat of the entry, kept current by the normal refresh
    property var entry: {
        var list = tracker.entries
        for (var i = 0; i < list.length; ++i) {
            if (list[i].chain === chain && list[i].address === address)
                return list[i]
        }
        return null
    }

    allowedOrientations: Orientation.All

    Component.onCompleted: tracker.openHistory(chain, address)
    Component.onDestruction: tracker.closeHistory()

    SilicaListView {
        id: list
        anchors.fill: parent
        model: tracker.historyTxs
        currentIndex: -1

        PullDownMenu {
            busy: tracker.historyBusy
            MenuItem {
                text: qsTr("Copy address")
                onClicked: Clipboard.text = page.address
            }
            MenuItem {
                text: qsTr("Refresh")
                enabled: !tracker.historyBusy
                onClicked: tracker.refreshHistory()
            }
        }

        header: Column {
            width: list.width
            spacing: Theme.paddingSmall

            PageHeader {
                title: page.label !== "" ? page.label : F.shortAddress(page.address)
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                text: page.address
                wrapMode: Text.WrapAnywhere
                font.pixelSize: Theme.fontSizeExtraSmall
                font.family: "monospace"
                color: Theme.highlightColor
                MouseArea {
                    anchors.fill: parent
                    onClicked: Clipboard.text = page.address
                }
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: page.entry !== null && page.entry.confirmedText !== ""
                text: page.entry ? page.entry.confirmedText + " " + page.entry.symbol : ""
                font.pixelSize: Theme.fontSizeExtraLarge
                color: Theme.highlightColor
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: Theme.fontSizeMedium
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: page.entry !== null && page.entry.pendingText !== ""
                text: page.entry ? qsTr("Pending %1 %2").arg(page.entry.pendingText).arg(page.entry.symbol) : ""
                font.pixelSize: Theme.fontSizeSmall
                color: Theme.secondaryHighlightColor
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: page.entry !== null && page.entry.fiatText !== ""
                text: page.entry ? page.entry.fiatText : ""
                font.pixelSize: Theme.fontSizeLarge
                color: Theme.primaryColor
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: tracker.historyTxs.length > 0
                text: qsTr("Fiat values are at the current price, not the price on the day of the transaction")
                wrapMode: Text.Wrap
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

            Column {
                id: info
                anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter
                          leftMargin: Theme.horizontalPageMargin; rightMargin: Theme.horizontalPageMargin }

                Row {
                    width: parent.width
                    spacing: Theme.paddingMedium
                    Label {
                        width: parent.width - fiatLabel.width - parent.spacing
                        text: modelData.amountText
                        truncationMode: TruncationMode.Fade
                        color: item.highlighted ? Theme.highlightColor
                               : modelData.received ? Theme.highlightColor : Theme.primaryColor
                    }
                    Label {
                        id: fiatLabel
                        text: modelData.fiatText !== "" ? qsTr("%1 now").arg(modelData.fiatText) : ""
                        font.pixelSize: Theme.fontSizeSmall
                        color: Theme.secondaryColor
                    }
                }
                Label {
                    width: parent.width
                    text: modelData.confirmed
                          ? modelData.timeText + (modelData.confirmations > 0
                                                  ? " · " + qsTr("%n confirmation(s)", "", modelData.confirmations) : "")
                          : qsTr("Pending")
                    font.pixelSize: Theme.fontSizeExtraSmall
                    color: modelData.confirmed ? Theme.secondaryColor : Theme.secondaryHighlightColor
                    truncationMode: TruncationMode.Fade
                }
                Label {
                    width: parent.width
                    visible: modelData.feeText !== ""
                    text: qsTr("Fee %1").arg(modelData.feeText)
                    font.pixelSize: Theme.fontSizeExtraSmall
                    color: Theme.secondaryColor
                }
                Label {
                    width: parent.width
                    text: modelData.shortTxid
                    font.pixelSize: Theme.fontSizeExtraSmall
                    font.family: "monospace"
                    color: Theme.secondaryColor
                }
            }

            Component {
                id: contextMenu
                ContextMenu {
                    MenuItem {
                        text: qsTr("Copy transaction ID")
                        onClicked: Clipboard.text = modelData.txid
                    }
                    MenuItem {
                        text: qsTr("Open in browser")
                        visible: tracker.txExplorerUrl(modelData.txid) !== ""
                        onClicked: Qt.openUrlExternally(tracker.txExplorerUrl(modelData.txid))
                    }
                }
            }
        }

        footer: Column {
            width: list.width
            Item { width: 1; height: Theme.paddingMedium }
            BusyIndicator {
                anchors.horizontalCenter: parent.horizontalCenter
                size: BusyIndicatorSize.Small
                running: tracker.historyBusy
                visible: running
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: tracker.historyError !== ""
                text: tracker.historyError
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeSmall
                color: Theme.errorColor
            }
            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: tracker.historyHasMore && !tracker.historyBusy
                text: qsTr("Load more")
                onClicked: tracker.loadMoreHistory()
            }
            Item { width: 1; height: Theme.paddingLarge }
        }

        ViewPlaceholder {
            enabled: list.count === 0 && !tracker.historyBusy && tracker.historyError === ""
            text: qsTr("No transactions")
        }

        VerticalScrollDecorator { }
    }
}
