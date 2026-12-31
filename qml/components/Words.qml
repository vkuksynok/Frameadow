pragma Singleton

import QtQuick

QtObject {
    // "3 photos", "2 videos", or "5 items" for a mixture
    function count(total, videos) {
        return videos === 0 ? qsTr("%n photo(s)", "", total)
             : videos === total ? qsTr("%n video(s)", "", total) : qsTr("%n item(s)", "", total)
    }
}
