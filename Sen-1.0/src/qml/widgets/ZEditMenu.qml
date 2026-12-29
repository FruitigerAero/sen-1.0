import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Sen

ZPopup {
    id: menu
    property var target: null
    readonly property bool secret: target !== null && target.echoMode !== undefined && target.echoMode !== TextInput.Normal
    readonly property bool editable: target !== null && !target.readOnly
    readonly property bool hasSelection: target !== null && (target.selectedText || "").length > 0
    readonly property bool hasText: target !== null && (target.text || "").length > 0

    parent: Overlay.overlay
    margins: Theme.dp(8)
    padding: Theme.dp(6)
    width: Theme.dp(200)
    height: menuCol.implicitHeight + Theme.dp(12)
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    background: Rectangle {
        color: Theme.surface
        radius: Theme.shapeSmall
        border.color: ThemeManager.borderColor
    }

    function openAt(p: point): void {
        if (!menu.target) return;
        const q = menu.target.mapToItem(Overlay.overlay, p.x, p.y);
        const h = menu.height;
        menu.x = Math.max(8, Math.min(q.x, Overlay.overlay.width - menu.width - 8));
        menu.y = Math.max(8, q.y + h > Overlay.overlay.height - 8 ? q.y - h : q.y);
        menu.open();
    }

    function act(action: var): void {
        menu.target.forceActiveFocus();
        action();
        menu.close();
    }

    contentItem: ColumnLayout {
        id: menuCol
        spacing: 2

        ZMenuRow {
            label: I18n.t("Hoàn tác", "Undo")
            shortcut: ZaloClient.shortcuts.primaryText("edit.undo")
            enabled: menu.editable && menu.target.canUndo
            opacity: enabled ? 1 : 0.4
            onTriggered: menu.act(() => menu.target.undo())
        }
        ZMenuRow {
            label: I18n.t("Làm lại", "Redo")
            shortcut: ZaloClient.shortcuts.primaryText("edit.redo")
            enabled: menu.editable && menu.target.canRedo
            opacity: enabled ? 1 : 0.4
            onTriggered: menu.act(() => menu.target.redo())
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.topMargin: 4
            Layout.bottomMargin: 4
            Layout.preferredHeight: 1
            color: ThemeManager.borderColor
        }
        ZMenuRow {
            visible: !menu.secret
            label: I18n.t("Cắt", "Cut")
            shortcut: ZaloClient.shortcuts.primaryText("edit.cut")
            enabled: menu.editable && menu.hasSelection
            opacity: enabled ? 1 : 0.4
            onTriggered: menu.act(() => menu.target.cut())
        }
        ZMenuRow {
            visible: !menu.secret
            label: I18n.t("Sao chép", "Copy")
            shortcut: ZaloClient.shortcuts.primaryText("edit.copy")
            enabled: menu.hasSelection
            opacity: enabled ? 1 : 0.4
            onTriggered: menu.act(() => menu.target.copy())
        }
        ZMenuRow {
            label: I18n.t("Dán", "Paste")
            shortcut: ZaloClient.shortcuts.primaryText("edit.paste")
            enabled: menu.editable
            opacity: enabled ? 1 : 0.4
            onTriggered: menu.act(() => menu.target.paste())
        }
        ZMenuRow {
            label: I18n.t("Xóa", "Delete")
            enabled: menu.editable && menu.hasSelection
            opacity: enabled ? 1 : 0.4
            onTriggered: menu.act(() => menu.target.remove(menu.target.selectionStart, menu.target.selectionEnd))
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.topMargin: 4
            Layout.bottomMargin: 4
            Layout.preferredHeight: 1
            color: ThemeManager.borderColor
        }
        ZMenuRow {
            label: I18n.t("Chọn tất cả", "Select all")
            shortcut: ZaloClient.shortcuts.primaryText("edit.selectAll")
            enabled: menu.hasText
            opacity: enabled ? 1 : 0.4
            onTriggered: menu.act(() => menu.target.selectAll())
        }
    }
}
