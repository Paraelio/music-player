pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog

    required property AccountController account
    required property color accent
    property bool selecting: false
    property bool confirmingLogout: false
    property bool browserTouched: false
    readonly property bool choosingBrowser: selecting || account.status === AccountController.SignedOut
    readonly property bool writing: account.activity === AccountController.Saving
                                    || account.activity === AccountController.SigningOut

    function selectDefaultBrowser(): void {
        if (dialog.browserTouched)
            return
        const index = dialog.account.defaultBrowserIndex
        if (index >= 0 && browserChoice.currentIndex !== index)
            browserChoice.currentIndex = index
    }

    title: qsTr("Conta do YouTube Music")
    modal: true
    focus: true
    padding: 21
    closePolicy: writing ? Popup.NoAutoClose : Popup.CloseOnEscape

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

    function statusText(): string {
        switch (account.activity) {
        case AccountController.Checking: return qsTr("Verificando a sessão…")
        case AccountController.Finding: return qsTr("Buscando contas no navegador…")
        case AccountController.Saving: return qsTr("Verificando e salvando a conta selecionada…")
        case AccountController.SigningOut: return qsTr("Desconectando a conta…")
        }
        switch (account.status) {
        case AccountController.Offline: return qsTr("Aguardando conexão com o backend.")
        case AccountController.SignedOut: return qsTr("Entre para ver sua biblioteca e ouvir músicas.")
        case AccountController.SignedIn: return qsTr("Sua sessão está ativa.")
        case AccountController.Expired: return qsTr("Sua sessão expirou. Entre novamente no navegador.")
        case AccountController.NetworkError: return qsTr("Não foi possível verificar a sessão por falha de conexão. Tente novamente quando a rede voltar.")
        case AccountController.VerificationError: return qsTr("Não foi possível verificar a sessão. Tente novamente.")
        default: return qsTr("Verifique sua sessão para confirmar o acesso.")
        }
    }

    onOpened: {
        if (!choosingBrowser)
            account.verify()
    }
    onClosed: {
        account.cancelSelection()
        selecting = false
        confirmingLogout = false
        browserTouched = false
    }

    Connections {
        target: dialog.account
        function onSessionChanged(): void {
            dialog.selecting = false
            dialog.confirmingLogout = false
        }
        function onChanged(): void {
            dialog.selectDefaultBrowser()
        }
    }

    contentItem: ColumnLayout {
        spacing: 12

        Label {
            Layout.fillWidth: true
            text: dialog.statusText()
            color: Theme.color("foreground", "#f3f5fc")
            wrapMode: Text.WordWrap
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: dialog.choosingBrowser && !dialog.confirmingLogout
            spacing: 9

            Label {
                Layout.fillWidth: true
                text: qsTr("Escolha seu navegador, abra o YouTube Music e faça login. Depois volte ao Paraelio Music para buscar suas contas.")
                color: Theme.color("muted", "#bfc8dc")
                wrapMode: Text.WordWrap
            }

            ComboBox {
                id: browserChoice
                objectName: "browserChoice"
                Layout.fillWidth: true
                model: dialog.account.browsers
                textRole: "name"
                valueRole: "id"
                enabled: dialog.account.canChange
                Accessible.name: qsTr("Navegador")
                Component.onCompleted: dialog.selectDefaultBrowser()
                onActivated: {
                    dialog.browserTouched = true
                    dialog.account.cancelSelection()
                }
                delegate: ItemDelegate {
                    id: browserOption
                    required property int index
                    required property string name
                    required property bool available
                    width: browserChoice.width
                    text: browserOption.available
                        ? browserOption.name
                        : browserOption.name + " " + qsTr("(não instalado)")
                    enabled: browserOption.available
                    highlighted: browserChoice.highlightedIndex === browserOption.index
                    contentItem: Text {
                        text: browserOption.text
                        textFormat: Text.PlainText
                        font: browserOption.font
                        color: browserOption.enabled
                            ? dialog.palette.text : Theme.color("muted", "#bfc8dc")
                        elide: Text.ElideRight
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }

            Label {
                objectName: "browserHint"
                Layout.fillWidth: true
                visible: text.length > 0
                text: dialog.account.browserHint
                color: Theme.color("muted", "#bfc8dc")
                wrapMode: Text.WordWrap
            }

            RowLayout {
                ActionButton {
                    text: qsTr("Abrir YouTube Music")
                    showLabel: true
                    enabled: dialog.account.canChange
                    onClicked: dialog.account.openBrowser(browserChoice.currentValue)
                }
                ActionButton {
                    text: qsTr("Buscar contas")
                    showLabel: true
                    enabled: dialog.account.canChange
                    onClicked: dialog.account.findAccounts(browserChoice.currentValue)
                }
            }

            ComboBox {
                id: accountChoice
                objectName: "accountChoice"
                Layout.fillWidth: true
                model: dialog.account.accounts
                textRole: "label"
                visible: count > 0
                enabled: dialog.account.canChange
                Accessible.name: qsTr("Conta do YouTube Music")
                contentItem: Text {
                    leftPadding: 8
                    rightPadding: accountChoice.indicator.width + 8
                    text: accountChoice.displayText
                    textFormat: Text.PlainText
                    font: accountChoice.font
                    color: dialog.palette.text
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
                delegate: ItemDelegate {
                    id: accountOption
                    required property string label
                    width: accountChoice.width
                    text: label
                    contentItem: Text {
                        text: accountOption.text
                        textFormat: Text.PlainText
                        font: accountOption.font
                        color: dialog.palette.text
                        elide: Text.ElideRight
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }

            ActionButton {
                text: qsTr("Confirmar conta")
                showLabel: true
                emphasized: true
                accent: dialog.accent
                visible: accountChoice.count > 0
                enabled: dialog.account.canChange && accountChoice.currentIndex >= 0
                onClicked: dialog.account.selectAccount(accountChoice.currentIndex)
            }
        }

        Label {
            Layout.fillWidth: true
            visible: dialog.confirmingLogout
            text: qsTr("Desconectar esta conta do Paraelio Music? O login no navegador será mantido.")
            color: Theme.color("muted", "#bfc8dc")
            wrapMode: Text.WordWrap
        }

        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            text: dialog.account.message
            color: Theme.color("muted", "#bfc8dc")
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true

            ActionButton {
                text: qsTr("Verificar")
                showLabel: true
                visible: !dialog.choosingBrowser && !dialog.confirmingLogout
                enabled: dialog.account.status !== AccountController.Offline
                    && dialog.account.activity === AccountController.Idle
                onClicked: dialog.account.verify()
            }

            ActionButton {
                text: dialog.account.status === AccountController.Expired
                    ? qsTr("Entrar novamente") : qsTr("Trocar conta")
                showLabel: true
                visible: dialog.account.configured && !dialog.choosingBrowser && !dialog.confirmingLogout
                enabled: dialog.account.canChange
                onClicked: dialog.selecting = true
            }

            ActionButton {
                text: dialog.confirmingLogout ? qsTr("Confirmar saída") : qsTr("Sair da conta")
                showLabel: true
                visible: dialog.account.configured && !dialog.choosingBrowser
                enabled: dialog.account.canChange
                onClicked: {
                    if (dialog.confirmingLogout)
                        dialog.account.signOut()
                    else
                        dialog.confirmingLogout = true
                }
            }

            Item { Layout.fillWidth: true }

            ActionButton {
                text: dialog.confirmingLogout || dialog.selecting
                    || dialog.account.activity === AccountController.Finding
                    ? qsTr("Cancelar") : qsTr("Fechar")
                showLabel: true
                enabled: !dialog.writing
                onClicked: {
                    if (dialog.confirmingLogout) {
                        dialog.confirmingLogout = false
                    } else if (dialog.selecting || dialog.account.activity === AccountController.Finding) {
                        dialog.account.cancelSelection()
                        dialog.selecting = false
                    } else {
                        dialog.close()
                    }
                }
            }
        }
    }
}
