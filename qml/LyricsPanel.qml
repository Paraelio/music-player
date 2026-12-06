pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: panel

    required property LyricsController lyrics
    required property color accent
    property bool following: true
    readonly property bool timed: lyrics.state === "timed"
    readonly property bool plain: lyrics.state === "plain"
    readonly property string statusText: {
        switch (lyrics.state) {
        case "loading": return qsTr("Carregando letra…")
        case "instrumental": return qsTr("Faixa instrumental")
        case "unavailable": return qsTr("Letra indisponível para esta faixa")
        case "unsupported": return qsTr("Atualize o Paraelio Backend para ver letras")
        case "error": return qsTr("Não foi possível carregar a letra")
        default: return qsTr("Nenhuma faixa tocando")
        }
    }

    onVisibleChanged: {
        if (visible)
            following = true
        lyrics.setVisible(visible)
    }

    Component.onCompleted: lyrics.setVisible(visible)

    function followLine(): void {
        if (timed && following && lyrics.activeLine >= 0)
            verseList.positionViewAtIndex(lyrics.activeLine, ListView.Center)
    }

    Connections {
        target: panel.lyrics
        function onActiveLineChanged(): void { panel.followLine() }
        function onChanged(): void {
            if (panel.lyrics.state === "loading") {
                panel.following = true
                verseList.positionViewAtBeginning()
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: 16
        color: Theme.color("surface", "#e6151728")
        border.color: Theme.color("border", "#38ffffff")
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 8

        ListView {
            id: verseList
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: panel.timed || panel.plain
            clip: true
            focus: visible
            activeFocusOnTab: visible
            boundsBehavior: Flickable.StopAtBounds
            Accessible.name: qsTr("Letra da música")
            model: panel.timed ? panel.lyrics.lines : panel.plain ? [panel.lyrics.text] : []
            spacing: 6

            onMovementStarted: if (panel.timed) panel.following = false
            Keys.onUpPressed: scrollBy(-36)
            Keys.onDownPressed: scrollBy(36)
            Keys.onPressed: event => {
                if (event.key === Qt.Key_PageUp || event.key === Qt.Key_PageDown) {
                    scrollBy(event.key === Qt.Key_PageUp ? -height : height)
                    event.accepted = true
                }
            }

            function scrollBy(distance: real): void {
                panel.following = false
                contentY = Math.max(originY, Math.min(contentY + distance,
                    originY + contentHeight - height))
            }

            ScrollBar.vertical: ScrollBar {
                onPressedChanged: if (pressed && panel.timed) panel.following = false
            }

            delegate: Text {
                required property int index
                required property string modelData
                readonly property bool active: panel.timed && index === panel.lyrics.activeLine
                width: Math.max(0, verseList.width - 15)
                text: modelData
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
                color: active ? Theme.color("accent", Qt.lighter(panel.accent, 1.38))
                    : Theme.color("foreground", "#e7eaf7")
                font.pixelSize: 17
                font.weight: active ? Font.DemiBold : Font.Normal
            }
        }

        Text {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !verseList.visible
            text: panel.statusText
            color: Theme.color("foreground", "#e7eaf7")
            textFormat: Text.PlainText
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.Wrap
        }

        RowLayout {
            Layout.fillWidth: true

            Text {
                Layout.fillWidth: true
                text: panel.lyrics.source
                visible: text.length > 0
                color: Theme.color("muted", "#bec5d7")
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font.pixelSize: 12
            }

            ActionButton {
                visible: panel.timed && !panel.following
                text: qsTr("Seguir letra")
                showLabel: true
                accent: panel.accent
                diameter: 30
                onClicked: {
                    panel.following = true
                    panel.followLine()
                }
            }

            ActionButton {
                visible: panel.lyrics.state === "error"
                text: qsTr("Tentar novamente")
                showLabel: true
                accent: panel.accent
                diameter: 30
                onClicked: panel.lyrics.retry()
            }
        }
    }
}
