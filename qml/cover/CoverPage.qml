import QtQuick 2.0
import Sailfish.Silica 1.0
import "../js/format.js" as F

// Locked (before the PIN, or after Lock): only the name and the lock state, no addresses and no
// amounts. Unlocked: the totals, kept fresh by the refresh timer also while in the background.
CoverBackground {
    id: cover

    Column {
        visible: !tracker.unlocked
        anchors.centerIn: parent
        width: parent.width - 2 * Theme.paddingLarge
        spacing: Theme.paddingMedium

        Icon {
            anchors.horizontalCenter: parent.horizontalCenter
            source: "image://theme/icon-m-device-lock"
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            color: Theme.highlightColor
            text: qsTr("Crypto Address Tracker")
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: Theme.fontSizeSmall
            color: Theme.secondaryColor
            text: qsTr("Locked")
        }
    }

    Column {
        visible: tracker.unlocked
        anchors { left: parent.left; right: parent.right; top: parent.top
                  topMargin: Theme.paddingLarge; leftMargin: Theme.paddingLarge; rightMargin: Theme.paddingLarge }
        spacing: Theme.paddingSmall

        Label {
            text: qsTr("Crypto Address Tracker")
            font.pixelSize: Theme.fontSizeExtraSmall
            color: Theme.secondaryColor
            width: parent.width
            truncationMode: TruncationMode.Fade
        }
        // the value in the chosen currency first, the coin amount smaller below it
        Label {
            width: parent.width
            visible: tracker.entries.length > 0
            text: tracker.totalFiatText !== "" ? tracker.totalFiatText : "–"
            font.pixelSize: Theme.fontSizeLarge
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: Theme.fontSizeTiny
            color: Theme.highlightColor
        }
        Label {
            width: parent.width
            text: tracker.entries.length === 0 ? qsTr("No addresses")
                  : tracker.totalsText !== "" ? tracker.totalsText : "–"
            font.pixelSize: Theme.fontSizeSmall
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: Theme.fontSizeTiny
        }
        Label {
            width: parent.width
            visible: !tracker.busy && tracker.incompleteCount > 0 && tracker.entries.length > 0
            text: qsTr("Incomplete")
            font.pixelSize: Theme.fontSizeExtraSmall
            color: "#ef5350"
        }
    }

    // last refresh time in the bottom right corner, above the cover action
    Label {
        visible: tracker.unlocked
        anchors { right: parent.right; bottom: parent.bottom
                  rightMargin: Theme.paddingLarge
                  bottomMargin: Theme.itemSizeSmall + Theme.paddingSmall }
        text: tracker.busy ? qsTr("Refreshing…") : F.timeText(tracker.lastRefresh)
        font.pixelSize: Theme.fontSizeExtraSmall
        color: Theme.secondaryColor
        horizontalAlignment: Text.AlignRight
    }

    CoverActionList {
        enabled: tracker.unlocked
        CoverAction {
            iconSource: "image://theme/icon-cover-refresh"
            onTriggered: tracker.refresh()
        }
    }
}
