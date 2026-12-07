pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Shapes

ApplicationWindow {
    id: window

    required property PlayerController player
    required property UpdateController updater
    property bool startupProbe: false
    required property Appearance appearance
    required property bool startFullscreen
    readonly property bool onStage: player.section === "now"
    readonly property bool fullScreen: visibility === Window.FullScreen
    property bool restoreMaximized: false
    property color accent: Theme.color("accent", player.accent)
    property string noticeMessage
    property bool onboardingShown: false

    title: "Paraelio Music"
    width: 1060
    height: 760
    minimumWidth: 520
    minimumHeight: 510
    visible: false
    color: Theme.color("background", "#0a0a11")
    font.family: "Noto Sans"

    Behavior on accent { ColorAnimation { duration: 240; easing.type: Easing.OutCubic } }

    function toggleFullscreen(): void {
        if (fullScreen) {
            if (restoreMaximized)
                showMaximized()
            else
                showNormal()
        } else {
            restoreMaximized = visibility === Window.Maximized
            showFullScreen()
        }
    }

    function switchSection(section: string): void {
        player.openSection(section)
        if (section === "search")
            browser.focusSearch()
        else if (section === "now" && player.queueLength > 0)
            stage.focusPlay()
    }

    function openAccount(): void {
        onboardingShown = true
        accountDialog.open()
    }

    Component.onCompleted: {
        if (startupProbe)
            return
        Theme.colors = appearance.colors
        if (Theme.active) {
            palette.window = Theme.colors.surface
            palette.windowText = Theme.colors.foreground
            palette.base = Theme.colors.input
            palette.text = Theme.colors.foreground
            palette.button = Theme.colors.surface
            palette.buttonText = Theme.colors.foreground
            palette.mid = Theme.colors.border
            palette.highlight = Theme.colors.accent
            palette.highlightedText = Theme.inkOn(Theme.colors.accent)
            palette.toolTipBase = Theme.colors.surface
            palette.toolTipText = Theme.colors.foreground
        }
        if (startFullscreen)
            showFullScreen()
        else
            show()
        player.start()
    }

    Shortcut { sequence: "F11"; onActivated: window.toggleFullscreen() }
    Shortcut { sequence: "Ctrl+F"; onActivated: window.switchSection("search") }
    Shortcut { sequence: "Ctrl+D"; onActivated: downloadsDialog.open() }
    Shortcut { sequence: "Ctrl+J"; onActivated: queue.opened ? queue.close() : queue.open() }
    Shortcut {
        sequence: "Escape"
        enabled: !queue.visible && (!window.onStage || window.fullScreen)
        onActivated: {
            if (browser.hasCollection && !window.onStage)
                window.player.closeCollection()
            else if (!window.onStage)
                window.switchSection("now")
            else
                window.toggleFullscreen()
        }
    }

    Connections {
        target: window.player

        function onConnectionChanged(): void {
            if (window.player.connected && window.onStage && !queue.visible
                && (window.player.track.videoId || window.player.queueLength > 0)) {
                stage.focusPlay()
            }
        }

        function onNotice(message: string): void {
            window.noticeMessage = message
            noticeTimer.restart()
        }

        function onAccountChanged(): void {
            if (window.player.accountMissing && !window.onboardingShown)
                window.openAccount()
        }
    }

    Timer {
        id: noticeTimer
        interval: 4500
        onTriggered: window.noticeMessage = ""
    }

    background: Item {
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: Theme.color("surface", "#141626") }
                GradientStop { position: 0.66; color: Theme.color("input", "#100f1c") }
                GradientStop { position: 1; color: Theme.color("background", "#0a0a11") }
            }
        }

        Shape {
            id: halo
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer

            ShapePath {
                strokeColor: "transparent"
                fillGradient: RadialGradient {
                    centerX: halo.width / 2
                    centerY: halo.height * 0.37
                    focalX: centerX
                    focalY: centerY
                    centerRadius: Math.min(halo.width * 0.48, halo.height * 0.70)
                    GradientStop {
                        position: 0
                        color: Qt.rgba(window.accent.r, window.accent.g, window.accent.b, 0.18)
                    }
                    GradientStop {
                        position: 0.52
                        color: Qt.rgba(window.accent.r, window.accent.g, window.accent.b, 0.08)
                    }
                    GradientStop { position: 1; color: "transparent" }
                }
                startX: 0
                startY: 0
                PathLine { x: halo.width; y: 0 }
                PathLine { x: halo.width; y: halo.height }
                PathLine { x: 0; y: halo.height }
                PathLine { x: 0; y: 0 }
            }
        }

        Image {
            id: backdrop
            anchors.fill: parent
            source: window.player.backdrop
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            cache: false
            visible: false
        }

        MultiEffect {
            anchors.fill: parent
            source: backdrop
            blurEnabled: true
            blur: 1
            blurMax: 64
            saturation: -0.48
            visible: opacity > 0
            opacity: backdrop.status === Image.Ready ? (Theme.active ? 0.14 : 0.39) : 0
            Behavior on opacity { NumberAnimation { duration: 240 } }
        }

        Rectangle {
            anchors.fill: parent
            color: Theme.color("background", "#26050810")
            visible: backdrop.status === Image.Ready
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        MainHeader {
            Layout.fillWidth: true
            section: window.player.section
            accent: window.accent
            fullScreen: window.fullScreen
            onSectionRequested: (section) => {
                if (section === "downloads")
                    downloadsDialog.open()
                else
                    window.switchSection(section)
            }
            onFullscreenRequested: window.toggleFullscreen()
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Stage {
                id: stage
                player: window.player
                accent: window.accent
                anchors.fill: parent
                visible: window.onStage
                onQueueRequested: queue.open()
                onAddTrackToPlaylist: (videoId, title) => playlistPicker.openTrack(videoId, title)
            }

            BrowserPanel {
                id: browser
                player: window.player
                accent: window.accent
                anchors.centerIn: parent
                width: Math.min(820, parent.width - 38)
                height: parent.height - 12
                visible: !window.onStage
                onAddTrackToPlaylist: (videoId, title) => playlistPicker.openTrack(videoId, title)
            }
        }

        Rectangle {
            id: miniPlayer
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Math.min(820, window.width - 38)
            Layout.preferredHeight: 65
            Layout.topMargin: 5
            radius: 19
            color: Theme.color("surface", "#df141420")
            border.color: Theme.color("foreground", "#2dffffff")
            visible: !window.onStage

            RowLayout {
                anchors.fill: parent
                anchors.margins: 9
                spacing: 10

                Image {
                    Layout.preferredWidth: 41
                    Layout.preferredHeight: 41
                    Layout.leftMargin: 4
                    source: window.player.cover
                    asynchronous: true
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1

                    Text {
                        Layout.fillWidth: true
                        text: window.player.track.title || qsTr("Nenhuma faixa tocando")
                        color: Theme.color("foreground", "#f6f6ff")
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                    }

                    Text {
                        Layout.fillWidth: true
                        visible: text.length > 0
                        text: window.player.track.subtitle || ""
                        color: Theme.color("muted", "#b5bdd3")
                        font.pixelSize: 13
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                    }
                }

                ActionButton {
                    symbol: "previous"
                    text: qsTr("Faixa anterior")
                    enabled: stage.canPlay
                    onClicked: window.player.previous()
                }

                ActionButton {
                    symbol: window.player.playing ? "pause" : "play"
                    text: window.player.playing ? qsTr("Pausar") : qsTr("Reproduzir")
                    enabled: stage.canPlay
                    emphasized: true
                    accent: window.accent
                    diameter: 42
                    onClicked: window.player.togglePlayback()
                }

                ActionButton {
                    symbol: "next"
                    text: qsTr("Próxima faixa")
                    enabled: stage.canPlay
                    onClicked: window.player.next()
                }

                ActionButton {
                    symbol: "queue"
                    text: qsTr("Fila de reprodução")
                    onClicked: queue.open()
                }
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 38

            ActionButton {
                id: retryBackend
                anchors.right: parent.right
                anchors.rightMargin: serviceStatus.anchors.leftMargin
                anchors.verticalCenter: parent.verticalCenter
                visible: window.player.retryRequired
                text: qsTr("Tentar novamente")
                showLabel: true
                onClicked: window.player.retryConnection()
            }

            ActionButton {
                id: accountButton
                anchors.right: parent.right
                anchors.rightMargin: serviceStatus.anchors.leftMargin
                anchors.verticalCenter: parent.verticalCenter
                visible: window.player.connected
                text: window.player.accountMissing ? qsTr("Entrar") : qsTr("Conta")
                showLabel: true
                onClicked: window.openAccount()
            }

            ActionButton {
                id: preferencesButton
                anchors.right: retryBackend.visible ? retryBackend.left
                    : accountButton.visible ? accountButton.left : parent.right
                anchors.rightMargin: retryBackend.visible || accountButton.visible ? 8 : serviceStatus.anchors.leftMargin
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Preferências")
                showLabel: true
                onClicked: preferencesDialog.open()
            }

            ActionButton {
                id: refreshPlaylist
                anchors.right: preferencesButton.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                visible: window.player.connected && window.player.playlists.trackOperation
                    && window.player.playlists.needsRefresh
                enabled: window.player.account.configured
                text: qsTr("Atualizar playlist")
                showLabel: true
                onClicked: window.player.playlists.refresh()
            }

            Text {
                id: serviceStatus
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: parent.left
                anchors.leftMargin: window.width < 700 ? 17 : 28
                anchors.right: refreshPlaylist.visible ? refreshPlaylist.left : preferencesButton.left
                anchors.rightMargin: 12
                text: !window.player.connected ? (window.player.connectionError || qsTr("Conectando ao backend…"))
                    : window.player.playbackError ? window.player.playbackError
                    : window.player.accountMissing ? qsTr("Entre no YouTube Music para acessar sua biblioteca")
                    : window.player.account.status === AccountController.Expired ? qsTr("Sessão expirada · entre novamente em Conta")
                    : window.player.playlists.trackOperation ? window.player.playlists.message
                    : ""
                color: window.player.playbackError ? Theme.color("danger", "#ffc0c7") : Theme.color("muted", "#aeb6cc")
                font.pixelSize: 13
                elide: Text.ElideRight
                textFormat: Text.PlainText
                ToolTip.visible: connectionHover.hovered && truncated && !window.player.connected
                ToolTip.text: text
                ToolTip.delay: 500

                HoverHandler { id: connectionHover }
            }

            Rectangle {
                anchors.centerIn: parent
                visible: window.noticeMessage.length > 0
                width: Math.min(label.implicitWidth + 26, parent.width - 26)
                height: 30
                radius: 15
                color: Theme.color("surface", "#f0212436")
                border.color: Theme.color("foreground", "#30ffffff")

                Text {
                    id: label
                    anchors.centerIn: parent
                    width: parent.width - 26
                    text: window.noticeMessage
                    color: Theme.color("foreground", "#f3f5fc")
                    font.pixelSize: 13
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                    textFormat: Text.PlainText
                }
            }
        }
    }

    QueuePanel {
        id: queue
        player: window.player
        accent: window.accent
    }

    AccountDialog {
        id: accountDialog
        anchors.centerIn: Overlay.overlay
        width: Math.min(500, window.width - 32)
        account: window.player.account
        accent: window.accent
    }

    DownloadsDialog {
        id: downloadsDialog
        anchors.centerIn: Overlay.overlay
        width: Math.min(660, window.width - 28)
        height: Math.min(520, window.height - 42)
        downloads: window.player.downloads
        accent: window.accent
        onRecordingPlayed: window.switchSection("now")
    }

    PreferencesDialog {
        id: preferencesDialog
        anchors.centerIn: Overlay.overlay
        width: Math.min(500, window.width - 32)
        preferences: window.player.preferences
        appearance: window.appearance
        accent: window.accent
        updater: window.updater
        onUpdatesRequested: {
            preferencesDialog.close()
            updateDialog.open()
            window.updater.check()
        }
    }

    UpdateDialog {
        id: updateDialog
        anchors.centerIn: Overlay.overlay
        width: Math.min(510, window.width - 32)
        updater: window.updater
        accent: window.accent
    }

    PlaylistPicker {
        id: playlistPicker
        anchors.centerIn: Overlay.overlay
        width: Math.min(500, window.width - 32)
        accent: window.accent
        playlists: window.player.playlists
    }

    Connections {
        target: window.player.account
        function onSessionChanged(): void { playlistPicker.close() }
    }

    Overlay.modal: Rectangle { color: Theme.color("background", "#95070910") }
}
