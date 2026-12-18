.pragma library

// "bc1q03hh…2g9xh": the start and the end are what people compare
function shortAddress(address) {
    if (!address || address.length <= 18)
        return address || ""
    return address.slice(0, 8) + "…" + address.slice(-6)
}

function timeText(ms) {
    return ms > 0 ? Qt.formatTime(new Date(ms), "hh:mm") : ""
}
