import QtQuick 2.0
import Sailfish.Silica 1.0
import "pages"

ApplicationWindow {
    id: app

    // every start asks for the PIN (or to choose one on the first start)
    initialPage: tracker.unlocked ? listPage : pinPage
    Component { id: pinPage; PinPage { mode: tracker.walletExists ? "unlock" : "create" } }
    Component { id: listPage; MainPage { } }
    cover: Qt.resolvedUrl("cover/CoverPage.qml")
    allowedOrientations: defaultAllowedOrientations

    // The tracker returns error codes, never English text.
    function errorText(code) {
        switch (code) {
        case "pin_not_digits": return qsTr("The PIN can only contain digits.")
        case "pin_too_short": return qsTr("The PIN must have at least %1 digits.").arg(tracker.minPin)
        case "pin_too_long": return qsTr("The PIN can have at most %1 digits.").arg(tracker.maxPin)
        case "wallet_exists": return qsTr("Addresses are already saved.")
        case "wallet_damaged": return qsTr("The address file is damaged.")
        case "wallet_version": return qsTr("The address file was made by a newer version of the app.")
        case "wallet_locked": return qsTr("The app is locked.")
        case "wrong_pin": return qsTr("Wrong PIN.")
        case "too_many_pins": return qsTr("Too many wrong PINs.")
        case "wrong_current_pin": return qsTr("The current PIN is wrong.")
        case "save_failed": return qsTr("Could not save the addresses.")
        case "crypto_missing": return qsTr("The system encryption library (OpenSSL) is not available.")
        default: return qsTr("Internal error")
        }
    }

    // Replace the whole page stack with one page, even if a page transition is running.
    function resetTo(url, props) {
        if (pageStack.busy) pageStack.completeAnimation()
        pageStack.clear()
        pageStack.push(Qt.resolvedUrl(url), props || {}, PageStackAction.Immediate)
    }

    function showPin() {
        resetTo("pages/PinPage.qml", { mode: tracker.walletExists ? "unlock" : "create" })
    }

    // By default the app locks only when it ends or when the user picks Lock: leaving the
    // foreground does not lock, so the cover keeps showing fresh totals. The setting "Lock when
    // leaving the foreground" locks as soon as the app is not active.
    onApplicationActiveChanged: tracker.setAppActive(applicationActive)
    Connections {
        target: tracker
        onUnlockedChanged: {
            if (tracker.unlocked) app.resetTo("pages/MainPage.qml")
            else app.showPin()
        }
    }
}
