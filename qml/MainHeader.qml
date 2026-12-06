pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Item {
    id: root

    required property string section
    required property color accent
    property bool fullScreen: false
    signal sectionRequested(string section)
    signal fullscreenRequested()

    readonly property int edgeMargin: width < 700 ? 17 : 28
    // The labelled pill needs room beside the product name and window controls.
    readonly property bool showNavigationLabels: width >= 1150
    readonly property bool maximized: Window.window
        ? Window.window.visibility === Window.Maximized : false

    implicitHeight: 70

    RowLayout {
        id: brand
        objectName: "brand"
        anchors.left: parent.left
        anchors.leftMargin: root.edgeMargin
        anchors.verticalCenter: parent.verticalCenter
        spacing: 9

        Glyph {
            name: "now"
            color: Theme.color("foreground", "#ccd6ef")
            Layout.preferredWidth: 26
            Layout.preferredHeight: 26
        }

        Text {
            visible: root.width >= 700
            text: "Paraelio Music"
            color: Theme.color("foreground", "#f5f6ff")
            font.pixelSize: 18
            font.weight: Font.DemiBold
        }
    }

    Rectangle {
        id: navigationPill
        objectName: "navigation"
        readonly property real gap: 8
        readonly property real leftLimit: brand.x + brand.width + gap
        readonly property real rightLimit: controls.x - gap - width
        anchors.verticalCenter: parent.verticalCenter
        width: navigation.implicitWidth + 12
        height: navigation.implicitHeight + 10
        x: Math.max(leftLimit, Math.min((root.width - width) / 2, rightLimit))
        radius: height / 2
        color: Theme.color("surface", "#a4141421")
        border.color: Theme.color("foreground", "#26ffffff")

        RowLayout {
            id: navigation
            anchors.centerIn: parent
            spacing: 5

            Repeater {
                id: navigationRepeater
                objectName: "navigationRepeater"
                model: [
                    {key: "now", label: qsTr("Player")},
                    {key: "home", label: qsTr("Início")},
                    {key: "search", label: qsTr("Buscar")},
                    {key: "library", label: qsTr("Biblioteca")},
                    {key: "history", label: qsTr("Histórico")},
                    {key: "downloads", label: qsTr("Downloads")}
                ]

                ActionButton {
                    required property var modelData
                    diameter: 35
                    symbol: modelData.key
                    text: modelData.label
                    showLabel: root.showNavigationLabels
                    selected: root.section === modelData.key
                    accent: root.accent
                    onClicked: root.sectionRequested(modelData.key)
                }
            }
        }
    }

    RowLayout {
        id: controls
        objectName: "windowControls"
        anchors.right: parent.right
        anchors.rightMargin: root.edgeMargin
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2

        ActionButton {
            objectName: "fullscreenButton"
            symbol: root.fullScreen ? "restore" : "fullscreen"
            text: root.fullScreen ? qsTr("Sair da tela cheia (F11)") : qsTr("Tela cheia (F11)")
            onClicked: root.fullscreenRequested()
        }

        ActionButton {
            objectName: "minimizeButton"
            symbol: "minimize"
            text: qsTr("Minimizar")
            onClicked: {
                if (Window.window)
                    Window.window.showMinimized()
            }
        }

        ActionButton {
            objectName: "maximizeButton"
            symbol: root.maximized ? "restore" : "maximize"
            text: root.maximized ? qsTr("Restaurar") : qsTr("Maximizar")
            onClicked: {
                const target = Window.window
                if (!target)
                    return
                if (root.maximized)
                    target.showNormal()
                else
                    target.showMaximized()
            }
        }

        ActionButton {
            objectName: "closeButton"
            symbol: "close"
            text: qsTr("Fechar")
            onClicked: {
                if (Window.window)
                    Window.window.close()
            }
        }
    }
}
