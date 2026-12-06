pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

ApplicationWindow {
    id: window

    required property string section
    property bool fullScreen: false
    property string requestedSection
    property int fullscreenRequests: 0

    width: 520
    height: 70
    visible: true

    MainHeader {
        objectName: "mainHeader"
        anchors.fill: parent
        section: window.section
        accent: "#879dda"
        fullScreen: window.fullScreen
        onSectionRequested: (section) => window.requestedSection = section
        onFullscreenRequested: window.fullscreenRequests++
    }
}
