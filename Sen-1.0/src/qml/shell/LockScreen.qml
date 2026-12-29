import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Sen

Rectangle {
    id: root
    color: Theme.surface
    property bool failed: false

    function submit(): void {
        if (passField.text.length === 0) return;
        root.failed = !ZaloClient.appLock.unlock(passField.text);
        passField.text = "";
        if (root.failed) passField.forceActiveFocus();
    }

    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: (wheel) => wheel.accepted = true }
    Component.onCompleted: passField.forceActiveFocus()

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 320)
        spacing: 16

        Image {
            Layout.alignment: Qt.AlignHCenter
            source: "image://appicon/" + Theme.accent.toString().replace("#", "")
            sourceSize.width: Math.ceil(72 * Screen.devicePixelRatio)
            sourceSize.height: Math.ceil(72 * Screen.devicePixelRatio)
            width: 72
            height: 72
        }
        Text {
            Layout.alignment: Qt.AlignHCenter
            text: I18n.t("Sen đã khóa", "Sen is locked")
            color: Theme.surfaceText
            font.family: Theme.fontFamily
            font.pixelSize: 20
            font.weight: Font.Medium
        }
        Text {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: I18n.t("Nhập mã khóa để tiếp tục", "Enter your passcode to continue")
            color: Theme.surfaceVariantText
            font.family: Theme.fontFamily
            font.pixelSize: 13
        }
        ZTextField {
            id: passField
            Layout.fillWidth: true
            echoMode: TextInput.Password
            enabled: ZaloClient.appLock.retryAfterSeconds === 0
            onEnabledChanged: if (enabled) forceActiveFocus()
            placeholderText: I18n.t("Mã khóa", "Passcode")
            font.family: Theme.fontFamily
            font.pixelSize: 14
            onAccepted: root.submit()
        }
        Text {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            visible: text.length > 0
            textFormat: Text.PlainText
            text: ZaloClient.appLock.retryAfterSeconds > 0
                  ? I18n.t("Sai quá nhiều lần. Thử lại sau ", "Too many attempts. Try again in ")
                    + ZaloClient.appLock.retryAfterSeconds + I18n.t(" giây", " seconds")
                  : (root.failed ? I18n.t("Mã khóa không đúng", "Wrong passcode") : "")
            color: Theme.badgeRed
            font.family: Theme.fontFamily
            font.pixelSize: 12
        }
        ZButton {
            Layout.fillWidth: true
            text: I18n.t("Mở khóa", "Unlock")
            enabled: passField.enabled && passField.text.length > 0
            onClicked: root.submit()
        }
        ZButton {
            objectName: "forgotPasscodeButton"
            Layout.alignment: Qt.AlignHCenter
            variant: "tonal"
            text: I18n.t("Quên mã khóa?", "Forgot passcode?")
            onClicked: forgotDialog.open()
        }
    }

    ZConfirmDialog {
        id: forgotDialog
        objectName: "forgotPasscodeDialog"
        maxWidth: 360
        danger: true
        title: I18n.t("Đăng xuất để đặt lại mã khóa?", "Sign out to reset the passcode?")
        okText: I18n.t("Đăng xuất", "Sign out")
        Text {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: I18n.t("Sen sẽ xóa mã khóa, đăng xuất và xóa tin nhắn đã lưu trên máy này. Đăng nhập lại để tải lại tin nhắn.",
                         "Sen removes the passcode, signs you out and deletes the messages saved on this computer. Sign in again to reload your messages.")
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
            color: ThemeManager.textColor
        }
        onAccepted: ZaloClient.forgetPasscodeAndLogout()
    }
}
