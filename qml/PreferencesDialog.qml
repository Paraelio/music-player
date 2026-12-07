pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog

    required property PreferencesController preferences
    required property Appearance appearance
    required property color accent
    property var updater: null
    signal updatesRequested()
    property bool confirmingClear: false
    property bool confirmingUninstall: false
    readonly property bool editable: preferences.connected && preferences.loaded
        && !preferences.busy && !confirmingClear
    readonly property bool dirty: autoplay.checked !== preferences.autoplay
        || syncHistory.checked !== preferences.syncHistory || mpris.checked !== preferences.mpris
        || cacheEnabled.checked !== preferences.cacheEnabled

    title: qsTr("Preferências")
    modal: true
    focus: true
    padding: 21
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

    function readValues(): void {
        autoplay.checked = preferences.autoplay
        syncHistory.checked = preferences.syncHistory
        mpris.checked = preferences.mpris
        cacheEnabled.checked = preferences.cacheEnabled
    }

    onOpened: {
        readValues()
        preferences.load()
    }
    onClosed: {
        confirmingClear = false
        confirmingUninstall = false
    }

    Connections {
        target: dialog.preferences
        function onValuesChanged(): void { dialog.readValues() }
        function onChanged(): void {
            if (!dialog.preferences.canClearCache)
                dialog.confirmingClear = false
        }
    }

    contentItem: ColumnLayout {
        spacing: 8

        CheckBox {
            Layout.fillWidth: true
            text: qsTr("Usar tema do pywal")
            checked: dialog.appearance.usePywal
            onToggled: dialog.appearance.setUsePywal(checked)
        }

        Label {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: text.length > 0
            text: dialog.appearance.message
            wrapMode: Text.WordWrap
        }

        Label {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.topMargin: 4
            visible: dialog.updater !== null
            text: qsTr("Instalação")
            font.bold: true
            wrapMode: Text.WordWrap
        }

        Label {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: dialog.updater !== null
            text: dialog.updater ? qsTr("Paraelio Music · Versão %1").arg(dialog.updater.current) : ""
            wrapMode: Text.WordWrap
        }

        ActionButton {
            text: qsTr("Verificar atualizações")
            showLabel: true
            accent: dialog.accent
            onClicked: dialog.updatesRequested()
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: dialog.updater !== null && dialog.updater.uninstallSupported
            spacing: 2

            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: qsTr("Desinstalar aplicativo")
                wrapMode: Text.WordWrap
            }
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: qsTr("Remova o Paraelio Music deste dispositivo.")
                wrapMode: Text.WordWrap
            }

            RowLayout {
                Layout.fillWidth: true

                ActionButton {
                    id: uninstallButton
                    text: qsTr("Desinstalar")
                    showLabel: true
                    visible: !dialog.confirmingUninstall
                    enabled: dialog.updater ? dialog.updater.canUninstall : false
                    onClicked: {
                        dialog.confirmingUninstall = true
                        cancelUninstall.forceActiveFocus()
                    }
                }
                ActionButton {
                    id: cancelUninstall
                    text: qsTr("Cancelar desinstalação")
                    showLabel: true
                    visible: dialog.confirmingUninstall
                    onClicked: {
                        dialog.confirmingUninstall = false
                        uninstallButton.forceActiveFocus()
                    }
                }
                ActionButton {
                    text: qsTr("Confirmar desinstalação")
                    showLabel: true
                    visible: dialog.confirmingUninstall
                    enabled: dialog.updater ? dialog.updater.canUninstall : false
                    onClicked: {
                        dialog.confirmingUninstall = false
                        if (dialog.updater)
                            dialog.updater.uninstall()
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                visible: dialog.confirmingUninstall
                text: qsTr("Desinstalar Paraelio Music? O aplicativo será encerrado e removido deste dispositivo. "
                           + "Suas configurações, sessões, histórico e músicas baixadas serão preservados.")
                wrapMode: Text.WordWrap
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            enabled: dialog.editable
            spacing: 2

            CheckBox {
                id: autoplay
                Layout.fillWidth: true
                text: qsTr("Recomendações ao fim da fila")
            }
            CheckBox {
                id: syncHistory
                Layout.fillWidth: true
                text: qsTr("Sincronizar o histórico com o YouTube Music")
            }
            CheckBox {
                id: mpris
                Layout.fillWidth: true
                text: qsTr("Controles de mídia do sistema (MPRIS)")
            }
            CheckBox {
                id: cacheEnabled
                Layout.fillWidth: true
                text: qsTr("Usar cache de áudio")
            }
        }

        RowLayout {
            Layout.fillWidth: true

            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: dialog.confirmingClear ? qsTr("Remover os arquivos de áudio em cache?")
                    : dialog.preferences.cacheUsage ? qsTr("%1 em cache").arg(dialog.preferences.cacheUsage)
                    : dialog.preferences.connected && dialog.preferences.busy ? qsTr("Consultando o cache…")
                    : qsTr("Uso do cache indisponível.")
                wrapMode: Text.WordWrap
            }

            ActionButton {
                text: qsTr("Atualizar uso")
                showLabel: true
                visible: !dialog.confirmingClear
                enabled: dialog.preferences.connected && !dialog.preferences.busy
                onClicked: dialog.preferences.refreshCacheUsage()
            }
            ActionButton {
                id: clearCache
                text: qsTr("Limpar cache")
                showLabel: true
                visible: !dialog.confirmingClear
                enabled: dialog.preferences.canClearCache
                onClicked: {
                    dialog.confirmingClear = true
                    cancelClear.forceActiveFocus()
                }
            }
            ActionButton {
                id: cancelClear
                text: qsTr("Cancelar")
                showLabel: true
                visible: dialog.confirmingClear
                onClicked: {
                    dialog.confirmingClear = false
                    clearCache.forceActiveFocus()
                }
            }
            ActionButton {
                text: qsTr("Confirmar limpeza")
                showLabel: true
                visible: dialog.confirmingClear
                enabled: dialog.preferences.canClearCache
                onClicked: {
                    dialog.confirmingClear = false
                    dialog.preferences.clearCache()
                }
            }
        }

        Label {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: text.length > 0
            text: dialog.preferences.cacheMessage
            wrapMode: Text.WordWrap
        }

        Label {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: text.length > 0
            text: dialog.preferences.message || (dialog.preferences.connected ? ""
                : qsTr("Aguardando conexão com o backend."))
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 5

            ActionButton {
                text: qsTr("Fechar")
                showLabel: true
                onClicked: dialog.close()
            }
            Item { Layout.fillWidth: true }
            ActionButton {
                text: qsTr("Carregar novamente")
                showLabel: true
                visible: dialog.preferences.connected && !dialog.preferences.loaded && !dialog.preferences.busy
                onClicked: dialog.preferences.load()
            }
            ActionButton {
                text: qsTr("Salvar")
                showLabel: true
                visible: dialog.preferences.loaded
                emphasized: enabled
                accent: dialog.accent
                enabled: dialog.editable && dialog.dirty
                onClicked: dialog.preferences.save(autoplay.checked, syncHistory.checked, mpris.checked,
                                                   cacheEnabled.checked)
            }
            ActionButton {
                text: qsTr("Reiniciar e aplicar")
                showLabel: true
                accent: dialog.accent
                emphasized: enabled
                visible: dialog.preferences.managed && dialog.preferences.restartRequired
                enabled: dialog.editable && !dialog.dirty
                onClicked: dialog.preferences.restartBackend()
            }
        }

        Label {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            color: Theme.color("muted", "#9aa3b8")
            text: dialog.preferences.backendVersion.length > 0
                ? qsTr("Backend: Versão %1").arg(dialog.preferences.backendVersion)
                : qsTr("Backend: Versão indisponível")
            elide: Text.ElideRight
            wrapMode: Text.WordWrap
        }
    }
}
