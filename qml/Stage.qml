pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: stage

    required property PlayerController player
    required property color accent
    signal queueRequested()
    signal addTrackToPlaylist(string videoId, string title)
    readonly property bool hasTrack: !!player.track.videoId
    readonly property bool canControl: player.connected && !player.busy
    readonly property bool canPlay: canControl && (hasTrack || player.queueLength > 0)
    property bool lyricsOpen: false
    readonly property int controlDiameter: width < 560 ? 49 : 58

    function focusPlay(): void { playButton.forceActiveFocus() }

    function timeText(seconds: real): string {
        const time = Math.max(0, Math.floor(seconds))
        const minutes = Math.floor(time / 60)
        const remainder = String(time % 60).padStart(2, "0")
        return minutes + ":" + remainder
    }

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(stage.width - 44, 700)
        spacing: 0

        Item {
            id: coverStage
            visible: !stage.lyricsOpen
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Math.min(410, stage.width - 54, Math.max(162, stage.height - 256))
            Layout.preferredHeight: width

            readonly property real coverSize: width * 0.73
            readonly property real progress: stage.player.duration > 0
                ? Math.min(1, seeker.value / stage.player.duration) : 0

            Rectangle {
                anchors.centerIn: parent
                width: parent.width * 0.79
                height: width
                radius: width / 2
                color: Theme.color("surface", "#34000000")
                border.color: Theme.color("foreground", "#1effffff")
            }

            Repeater {
                model: 64

                Rectangle {
                    required property int index
                    readonly property real angle: index * 2 * Math.PI / 64 - Math.PI / 2
                    readonly property real gap: coverStage.width * 0.417
                    width: index % 4 === 0 ? 2 : 1.5
                    height: Math.max(3, coverStage.width * (index % 4 === 0 ? 0.05 : 0.028))
                    radius: width / 2
                    x: coverStage.width / 2 + Math.cos(angle) * (gap + height / 2) - width / 2
                    y: coverStage.height / 2 + Math.sin(angle) * (gap + height / 2) - height / 2
                    rotation: index * 360 / 64
                    color: index / 64 < coverStage.progress ? Theme.color("foreground", Qt.lighter(stage.accent, 1.45)) : stage.accent
                    opacity: index / 64 < coverStage.progress ? 1 : (index % 4 === 0 ? 0.64 : 0.40)
                }
            }

            Image {
                anchors.centerIn: parent
                width: coverStage.coverSize
                height: width
                source: stage.player.cover
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                cache: false
                mipmap: true
            }

            Rectangle {
                anchors.centerIn: parent
                width: coverStage.coverSize
                height: width
                radius: width / 2
                color: "transparent"
                border.color: Theme.color("foreground", "#36ffffff")
                border.width: 1
            }

            Glyph {
                anchors.centerIn: parent
                name: "note"
                visible: !stage.hasTrack
                color: "#aab6d1"
                width: Math.min(48, coverStage.coverSize * 0.26)
                height: width
            }
        }

        LyricsPanel {
            id: lyricsPanel
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Math.min(520, stage.width - 44)
            Layout.preferredHeight: Math.min(410, Math.max(140, stage.height - 245))
            visible: stage.lyricsOpen && stage.visible
            lyrics: stage.player.lyrics
            accent: stage.accent
        }

        Text {
            Layout.fillWidth: true
            Layout.topMargin: 5
            text: stage.hasTrack ? (stage.player.track.title || qsTr("Faixa sem título"))
                                 : qsTr("Nenhuma faixa tocando")
            color: Theme.color("foreground", "#f7f7ff")
            font.pixelSize: stage.height > 520 ? 34 : 27
            font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            textFormat: Text.PlainText
        }

        Text {
            Layout.fillWidth: true
            Layout.topMargin: 4
            text: stage.hasTrack ? (stage.player.track.subtitle || "")
                : stage.player.connected ? qsTr("Busque uma música para começar")
                : qsTr("Aguardando o paraelio-backend")
            color: Theme.color("muted", "#bec5d7")
            font.pixelSize: stage.height > 520 ? 17 : 15
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            textFormat: Text.PlainText
        }

        RowLayout {
            id: seekRow
            Layout.preferredWidth: Math.min(490, parent.width)
            Layout.maximumWidth: Layout.preferredWidth
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 11
            spacing: 10

            Text {
                Layout.minimumWidth: 38
                text: stage.timeText(seeker.value)
                color: Theme.color("muted", "#b9c0d3")
                horizontalAlignment: Text.AlignRight
                font.pixelSize: 12
            }

            Slider {
                id: seeker
                Layout.fillWidth: true
                Layout.preferredHeight: 28
                enabled: stage.canControl && stage.hasTrack && stage.player.duration > 0
                to: Math.max(1, stage.player.duration)
                stepSize: 1
                live: true
                Accessible.name: qsTr("Posição da faixa")
                onPressedChanged: {
                    if (!pressed && enabled)
                        stage.player.seek(value)
                }
                onMoved: {
                    if (!pressed && enabled)
                        stage.player.seek(value)
                }
                Component.onCompleted: value = stage.player.position

                Connections {
                    target: stage.player
                    function onStatusChanged(): void {
                        if (!seeker.pressed)
                            seeker.value = stage.player.position
                    }
                }

                background: Rectangle {
                    x: seeker.leftPadding
                    y: (seeker.height - height) / 2
                    width: seeker.availableWidth
                    height: 4
                    radius: 2
                    color: Theme.color("foreground", "#35ffffff")

                    Rectangle {
                        width: seeker.visualPosition * parent.width
                        height: parent.height
                        radius: parent.radius
                        color: (Theme.active ? stage.accent : Qt.lighter(stage.accent, 1.36))
                    }
                }
                handle: Rectangle {
                    x: seeker.leftPadding + seeker.visualPosition * (seeker.availableWidth - width)
                    y: (seeker.height - height) / 2
                    width: 11
                    height: 11
                    radius: width / 2
                    color: seeker.enabled ? Theme.color("foreground", "#f4f5ff") : Theme.color("muted", "#81889d")
                    border.color: stage.accent
                    border.width: seeker.visualFocus ? 2 : 0
                }
            }

            Text {
                Layout.minimumWidth: 38
                text: stage.timeText(stage.player.duration)
                color: Theme.color("muted", "#b9c0d3")
                font.pixelSize: 12
            }
        }

        Rectangle {
            id: controls
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 10
            Layout.preferredWidth: controlsRow.implicitWidth + 32
            Layout.preferredHeight: controlsRow.implicitHeight + 16
            radius: height / 2
            color: Theme.color("surface", "#b20b0b14")
            border.color: Theme.color("foreground", "#2bffffff")

            RowLayout {
                id: controlsRow
                anchors.centerIn: parent
                spacing: stage.width < 560 ? 9 : 14

                ActionButton {
                    id: shuffleButton
                    accent: stage.accent
                    diameter: stage.controlDiameter - 6
                    symbol: "shuffle"
                    text: qsTr("Modo aleatório")
                    selected: stage.player.shuffle
                    enabled: stage.canControl
                    onClicked: stage.player.toggleShuffle()
                    KeyNavigation.left: queueButton
                    KeyNavigation.right: previousButton
                }

                ActionButton {
                    id: previousButton
                    diameter: stage.controlDiameter
                    symbol: "previous"
                    text: qsTr("Faixa anterior")
                    enabled: stage.canPlay
                    onClicked: stage.player.previous()
                    KeyNavigation.right: playButton
                }

                ActionButton {
                    id: playButton
                    diameter: stage.controlDiameter + 9
                    accent: stage.accent
                    symbol: stage.player.playing ? "pause" : "play"
                    text: stage.player.playing ? qsTr("Pausar") : qsTr("Reproduzir")
                    emphasized: true
                    enabled: stage.canPlay
                    onClicked: stage.player.togglePlayback()
                    KeyNavigation.right: nextButton
                }

                ActionButton {
                    id: nextButton
                    diameter: stage.controlDiameter
                    symbol: "next"
                    text: qsTr("Próxima faixa")
                    enabled: stage.canPlay
                    onClicked: stage.player.next()
                    KeyNavigation.right: queueButton
                }

                ActionButton {
                    id: queueButton
                    diameter: stage.controlDiameter - 6
                    symbol: "queue"
                    text: qsTr("Fila de reprodução")
                    onClicked: stage.queueRequested()
                }
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 12
            spacing: 7

            ActionButton {
                diameter: 34
                symbol: stage.player.repeat === "one" ? "repeatOne" : "repeat"
                text: stage.player.repeat === "one" ? qsTr("Repetir faixa")
                    : stage.player.repeat === "all" ? qsTr("Repetir fila") : qsTr("Repetição desativada")
                selected: stage.player.repeat !== "off"
                accent: stage.accent
                enabled: stage.canControl
                onClicked: stage.player.cycleRepeat()
            }

            ActionButton {
                diameter: 34
                symbol: stage.player.track.rating === "LIKE" ? "heartFilled" : "heart"
                text: stage.player.track.rating === "LIKE" ? qsTr("Remover gostei") : qsTr("Gostei")
                selected: stage.player.track.rating === "LIKE"
                accent: stage.accent
                enabled: stage.canControl && stage.hasTrack && !stage.player.track.offline
                onClicked: stage.player.rate(selected ? "unlike" : "like")
            }

            ActionButton {
                diameter: 34
                symbol: "queue"
                text: qsTr("Adicionar à playlist…")
                enabled: stage.hasTrack && !stage.player.track.offline && stage.player.playlists.canEdit
                onClicked: stage.addTrackToPlaylist(stage.player.track.videoId, stage.player.track.title)
            }

            ActionButton {
                diameter: 34
                symbol: "radio"
                text: qsTr("Iniciar rádio")
                enabled: stage.canControl && stage.hasTrack && !stage.player.track.offline
                onClicked: stage.player.startRadio(stage.player.track.videoId)
            }

            ActionButton {
                id: lyricsButton
                diameter: 34
                text: qsTr("Letra")
                showLabel: true
                selected: stage.lyricsOpen
                accent: stage.accent
                enabled: stage.hasTrack || stage.lyricsOpen
                onClicked: {
                    stage.lyricsOpen = !stage.lyricsOpen
                    if (stage.lyricsOpen)
                        lyricsPanel.forceActiveFocus()
                    else
                        lyricsButton.forceActiveFocus()
                }
            }

            ActionButton {
                diameter: 34
                symbol: "stop"
                text: qsTr("Parar")
                enabled: stage.canControl && stage.hasTrack
                onClicked: stage.player.stop()
            }

            Rectangle {
                Layout.leftMargin: 7
                Layout.rightMargin: 5
                Layout.preferredWidth: 1
                Layout.preferredHeight: 22
                color: Theme.color("foreground", "#26ffffff")
            }

            ActionButton {
                diameter: 34
                symbol: stage.player.volume > 0 ? "volume" : "mute"
                text: stage.player.volume > 0 ? qsTr("Silenciar") : qsTr("Restaurar volume")
                property int previousVolume: 80
                enabled: stage.canControl
                onClicked: {
                    if (stage.player.volume > 0) {
                        previousVolume = stage.player.volume
                        stage.player.setVolume(0)
                    } else {
                        stage.player.setVolume(previousVolume)
                    }
                }
            }

            Slider {
                id: volume
                Layout.preferredWidth: stage.width < 560 ? 70 : 92
                Layout.preferredHeight: 26
                enabled: stage.canControl
                to: 100
                stepSize: 1
                Accessible.name: qsTr("Volume")
                onPressedChanged: {
                    if (!pressed && enabled)
                        stage.player.setVolume(Math.round(value))
                }
                onMoved: {
                    if (!pressed && enabled)
                        stage.player.setVolume(Math.round(value))
                }
                Component.onCompleted: value = stage.player.volume

                Connections {
                    target: stage.player
                    function onStatusChanged(): void {
                        if (!volume.pressed)
                            volume.value = stage.player.volume
                    }
                }

                background: Rectangle {
                    x: volume.leftPadding
                    y: (volume.height - height) / 2
                    width: volume.availableWidth
                    height: 4
                    radius: 2
                    color: Theme.color("foreground", "#35ffffff")

                    Rectangle {
                        width: volume.visualPosition * parent.width
                        height: parent.height
                        radius: parent.radius
                        color: (Theme.active ? stage.accent : Qt.lighter(stage.accent, 1.36))
                    }
                }
                handle: Rectangle {
                    x: volume.leftPadding + volume.visualPosition * (volume.availableWidth - width)
                    y: (volume.height - height) / 2
                    width: 10
                    height: 10
                    radius: width / 2
                    color: Theme.color("foreground", "#e7ebf9")
                    border.color: stage.accent
                    border.width: volume.visualFocus ? 2 : 0
                }
            }
        }
    }
}
