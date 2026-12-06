pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog

    required property DownloadsController downloads
    required property color accent
    signal recordingPlayed()
    property string removalId: ""
    readonly property bool ready: downloads.state === "ready"
    readonly property bool editable: ready && !downloads.busy && !removalId

    title: qsTr("Downloads")
    modal: true
    focus: true
    padding: 18
    closePolicy: Popup.CloseOnEscape

    palette {
        window: Theme.color("surface", "#151622")
        windowText: Theme.color("foreground", "#f3f5fc")
        base: Theme.color("input", "#202232")
        text: Theme.color("foreground", "#f3f5fc")
        button: Theme.color("surface", "#252739")
        buttonText: Theme.color("foreground", "#f3f5fc")
    }

    background: Rectangle {
        radius: 18
        color: Theme.color("surface", "#151622")
        border.color: Theme.color("border", "#3a435a")
    }

    onOpened: {
        downloads.setVisible(true)
        address.forceActiveFocus()
    }

    onClosed: {
        downloads.setVisible(false)
        removalId = ""
    }

    Connections {
        target: dialog.downloads
        function onPlayed(): void {
            dialog.close()
            dialog.recordingPlayed()
        }
        function onChanged(): void {
            if (!dialog.ready)
                dialog.removalId = ""
        }
    }

    contentItem: ColumnLayout {
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            visible: dialog.ready

            TextField {
                id: address
                Layout.fillWidth: true
                placeholderText: qsTr("Link de um arquivo no Wikimedia Commons")
                placeholderTextColor: Theme.color("muted", "#a6b2cc")
                enabled: dialog.editable
                Accessible.name: placeholderText
                onAccepted: dialog.downloads.previewUrl(text)
                onTextEdited: dialog.downloads.dismissPreview()
            }

            ActionButton {
                text: qsTr("Conferir")
                showLabel: true
                accent: dialog.accent
                enabled: dialog.editable && address.text.trim().length > 0
                onClicked: dialog.downloads.previewUrl(address.text)
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: dialog.ready && !!dialog.downloads.preview.id

            Label {
                Layout.fillWidth: true
                text: qsTr("%1\n%2 · %3").arg(dialog.downloads.preview.title || "")
                    .arg(dialog.downloads.preview.artist || "").arg(dialog.downloads.preview.license || "")
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }

            ActionButton {
                text: qsTr("Baixar")
                showLabel: true
                accent: dialog.accent
                enabled: dialog.editable
                onClicked: dialog.downloads.start()
            }
        }

        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: {
                if (dialog.downloads.error)
                    return dialog.downloads.error
                switch (dialog.downloads.state) {
                case "unsupported": return qsTr("Atualize o Paraelio Backend para usar downloads.")
                case "loading": return qsTr("Carregando downloads…")
                case "disconnected": return qsTr("Aguardando o Paraelio Backend.")
                }
                return ""
            }
        }

        ActionButton {
            visible: dialog.downloads.state === "error"
            text: qsTr("Atualizar")
            showLabel: true
            accent: dialog.accent
            onClicked: dialog.downloads.refresh()
        }

        RowLayout {
            visible: !!dialog.removalId

            Label {
                Layout.fillWidth: true
                text: qsTr("Remover esta gravação da biblioteca offline?")
                wrapMode: Text.Wrap
            }

            ActionButton {
                text: qsTr("Cancelar")
                showLabel: true
                onClicked: dialog.removalId = ""
            }

            ActionButton {
                text: qsTr("Remover")
                showLabel: true
                accent: dialog.accent
                enabled: !dialog.downloads.busy
                onClicked: {
                    const id = dialog.removalId
                    dialog.removalId = ""
                    dialog.downloads.remove(id)
                }
            }
        }

        ScrollView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true

            ColumnLayout {
                width: list.availableWidth
                spacing: 14

                Label {
                    visible: dialog.downloads.jobs.length > 0
                    text: qsTr("Transferências")
                    font.weight: Font.DemiBold
                }

                Repeater {
                    model: dialog.downloads.jobs
                    DownloadRow {
                        required property var modelData
                        Layout.fillWidth: true
                        entry: modelData
                        editable: dialog.editable
                        accent: dialog.accent
                        onCancelRequested: dialog.downloads.cancel(entry.id)
                        onRetryRequested: dialog.downloads.retry(entry.id)
                        onRemoveRequested: dialog.removalId = entry.id
                    }
                }

                Label {
                    visible: dialog.downloads.tracks.length > 0
                    text: qsTr("Disponíveis offline")
                    font.weight: Font.DemiBold
                }

                Repeater {
                    model: dialog.downloads.tracks
                    DownloadRow {
                        required property var modelData
                        Layout.fillWidth: true
                        entry: modelData
                        editable: dialog.editable
                        accent: dialog.accent
                        onPlayRequested: dialog.downloads.play(entry.id)
                        onRemoveRequested: dialog.removalId = entry.id
                    }
                }

                Label {
                    visible: dialog.ready && dialog.downloads.jobs.length === 0
                        && dialog.downloads.tracks.length === 0
                    text: qsTr("Nenhuma gravação salva")
                }
            }
        }
    }

    footer: Item {
        implicitHeight: 47

        ActionButton {
            anchors.right: parent.right
            anchors.rightMargin: 18
            anchors.top: parent.top
            text: qsTr("Fechar")
            showLabel: true
            accent: dialog.accent
            onClicked: dialog.close()
        }
    }
}
