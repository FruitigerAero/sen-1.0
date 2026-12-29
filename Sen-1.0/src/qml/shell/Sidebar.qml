pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Templates as T
import QtQuick.Layouts
import QtQuick.Window
import Sen

Rectangle {
    id: root
    readonly property bool windowShowing: Window.window ? (Window.window.visible && Window.window.visibility !== Window.Minimized) : true
    objectName: "sidebar"
    width: Theme.sidebarWidth
    color: Theme.panel
    radius: Theme.shapeExtraLarge
    border.color: Theme.pondBorder
    border.width: 1
    clip: true

    property var menuConv: ({})
    property int pinnedCount: 0

    function refreshPinnedCount(): void {
        root.pinnedCount = ZaloClient.conversationModel.pinnedIds().length;
    }
    Component.onCompleted: root.refreshPinnedCount()
    Connections {
        target: ZaloClient.conversationModel
        function onRowsInserted() { root.refreshPinnedCount(); }
        function onRowsRemoved() { root.refreshPinnedCount(); }
        function onRowsMoved() { root.refreshPinnedCount(); }
        function onModelReset() { root.refreshPinnedCount(); }
        function onDataChanged() { root.refreshPinnedCount(); }
    }

    function openConvMenuFor(id: string, revealed: bool, p: point): void {
        const state = ZaloClient.conversationModel.menuState(id);
        root.openConvMenu(id, state.pinned, state.muted, state.unread, ZaloClient.isMarkedUnread(id), state.labelId,
                          revealed, p);
    }
    property int menuRevision: 0
    function openConvMenu(id: string, pinned: bool, muted: bool, unread: bool, marked: bool, labelId: int,
                          revealed: bool, p: point): void {
        root.menuConv = { id: id, isPinned: pinned, isMuted: muted, unread: unread, marked: marked,
                          labelId: labelId, revealed: revealed };
        root.menuRevision++;
        const h = Math.max(convMenu.height, convMenu.implicitHeight);
        convMenu.x = Math.max(8, Math.min(p.x, root.width - convMenu.width - 8));
        convMenu.y = Math.max(8, p.y + h > root.height - 8 ? p.y - h : p.y);
        convMenu.originPoint = p;
        convMenu.open();
    }
    property string filterMode: "type"
    function placeFilterMenu(menu: Popup, anchor: Item): void {
        const gap = 10;
        const origin = anchor.mapToItem(root, 0, 0);
        const h = Math.max(menu.height, menu.implicitHeight);
        const w = menu.width;
        const left = Math.max(8, Math.min(origin.x + anchor.width - w, root.width - w - 8));
        let top = origin.y + anchor.height + gap;
        if (top + h > root.height - 8) top = origin.y - h - gap;
        top = Math.max(8, Math.min(top, root.height - h - 8));
        menu.x = left - origin.x;
        menu.y = top - origin.y;
    }
    function openFilterMenu(mode: string): void {
        root.filterMode = mode;
        if (!typeFilterMenu.opened) {
            root.placeFilterMenu(typeFilterMenu, typeFilterButton);
            typeFilterMenu.open();
        } else {
            root.placeFilterMenu(typeFilterMenu, typeFilterButton);
        }
    }
    Timer {
        id: filterLeaveTimer
        interval: 220
        onTriggered: if (!labelFilterMouse.containsMouse && !typeFilterMouse.containsMouse && !filterMenuHover.hovered)
                         typeFilterMenu.close()
    }
    Timer {
        id: labelOpenTimer
        interval: 180
        onTriggered: if (labelFilterMouse.containsMouse) root.openFilterMenu("label")
    }
    function placeLabelSubMenu(): void {
        const p = labelParentRow.mapToItem(root, 0, 0);
        const gap = 4;
        const rootW = root.width;
        const rootH = root.height;
        const parentX = convMenu.x;
        const parentW = convMenu.width;
        const subW = labelSubMenu.width;
        const subH = Math.max(labelSubMenu.height, labelSubMenu.implicitHeight);
        const rightX = parentX + parentW + gap;
        labelSubMenu.x = rightX + subW <= rootW ? rightX : Math.max(8, parentX - subW - gap);
        labelSubMenu.y = Math.max(8, Math.min(p.y - 6, rootH - subH - 8));
    }
    function openLabelSubMenu(): void {
        if (!labelSubMenu.visible) labelSubMenu.open();
        root.placeLabelSubMenu();
    }
    Timer {
        id: labelSubLeaveTimer
        interval: 220
        onTriggered: if (!labelParentHover.hovered && !labelSubHover.hovered) labelSubMenu.close()
    }
    readonly property string trimmedSearchQuery: ZaloClient.conversationModel.searchQuery.trim()
    readonly property bool searching: root.trimmedSearchQuery.length > 0
    readonly property bool lookupEligible: root.searching && (ZaloClient.looksLikePhone(root.trimmedSearchQuery)
                                                              || root.trimmedSearchQuery.startsWith("@"))

    function foldText(t: string): string {
        return t.toLowerCase().normalize("NFD").replace(/[\u0300-\u036f]/g, "").replace(/đ/g, "d");
    }

    readonly property var commandActions: [
        { id: "settings", icon: "settings", vi: "Cài đặt", en: "Settings" },
        { id: "profile", icon: "user", vi: "Hồ sơ của bạn", en: "Your profile" },
        { id: "addfriend", icon: "user_add", vi: "Thêm bạn", en: "Add friend" },
        { id: "creategroup", icon: "group_add", vi: "Tạo nhóm", en: "Create group" },
        { id: "contacts", icon: "contacts", vi: "Danh bạ", en: "Contacts" },
        { id: "cloud", icon: "my_docs", vi: "My Documents", en: "My Documents" },
        { id: "screenshot", icon: "screenshot", vi: "Chụp màn hình", en: "Capture screenshot" },
        { id: "lock", icon: "lock", vi: "Khóa ứng dụng", en: "Lock app" },
        { id: "antipeek", icon: "eye_off", vi: "Chống nhìn lén", en: "Anti-peeking" },
        { id: "theme", icon: "palette", vi: "Đổi giao diện", en: "Toggle theme" }
    ]
    readonly property var matchedCommands: {
        const q = root.foldText(ZaloClient.conversationModel.searchQuery.trim());
        if (q.length === 0) return [];
        return root.commandActions.filter(function(cmd) {
            return root.foldText(cmd.vi).indexOf(q) >= 0 || root.foldText(cmd.en).indexOf(q) >= 0;
        });
    }

    function runCommand(id: string): void {
        searchInput.text = "";
        if (id === "settings") ZaloClient.openSettings("general");
        else if (id === "profile") ZaloClient.openUserProfile();
        else if (id === "addfriend") ZaloClient.openAddFriend();
        else if (id === "creategroup") ZaloClient.openCreateGroup();
        else if (id === "contacts") ZaloClient.setCurrentNavigationTab("contacts");
        else if (id === "cloud") ZaloClient.openMyCloud();
        else if (id === "screenshot") ZaloClient.requestScreenshot(false);
        else if (id === "lock") ZaloClient.appLock.lock();
        else if (id === "antipeek") ZaloClient.setAntiPeeking(!ZaloClient.antiPeeking);
        else if (id === "theme") ThemeManager.toggleTheme();
    }

    component LabelMenuRow: Rectangle {
        id: lrow
        property string labelText: ""
        property color dotColor: "transparent"
        property bool checked: false
        signal triggered()
        Layout.fillWidth: true
        Layout.preferredHeight: 32
        radius: Theme.shapeSmall
        color: lrowMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
        implicitWidth: Math.max(Theme.dp(200), Theme.dp(66) + lrowText.implicitWidth)
        RowLayout {
            id: menuRowLayout
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            spacing: 8
            Rectangle {
                Layout.preferredWidth: 12
                Layout.preferredHeight: 12
                radius: Theme.shapeSmall
                color: lrow.dotColor
                border.width: lrow.dotColor.a === 0 ? 1 : 0
                border.color: Theme.outlineVariant
            }
            Text {
                id: lrowText
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: lrow.labelText
                font.family: Theme.fontFamily
                font.pixelSize: 13
                color: Theme.surfaceText
            }
            ZIcon { visible: lrow.checked; name: "check"; size: 14; color: Theme.zaloBlue }
        }
        MouseArea {
            id: lrowMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: lrow.triggered()
        }
    }

    component ViewCategoryTab: Item {
        id: ctab
        property string categoryKey: ""
        property string title: ""
        readonly property bool selected: ZaloClient.conversationModel.viewMode === "normal"
                                         && ZaloClient.conversationModel.activeCategory === ctab.categoryKey
        height: parent ? parent.height : 36
        width: ctabLabel.implicitWidth

        Text {
            id: ctabLabel
            anchors.centerIn: parent
            textFormat: Text.PlainText
            text: ctab.title
            font.family: Theme.fontFamily
            font.weight: ctab.selected ? Font.Medium : Font.Normal
            font.pixelSize: 13
            color: ctab.selected ? Theme.bloom : Theme.surfaceVariantText
        }

        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                ZaloClient.conversationModel.setViewMode("normal");
                ZaloClient.conversationModel.setCategoryFilter(ctab.categoryKey);
            }
        }
    }

    component ViewTab: Item {
        id: vtab
        property string viewKey: ""
        property string title: ""
        property int badgeCount: 0
        readonly property bool selected: ZaloClient.conversationModel.viewMode === vtab.viewKey
        signal clicked()
        height: parent ? parent.height : 36
        width: vtabRow.implicitWidth
        Row {
            id: vtabRow
            anchors.centerIn: parent
            spacing: 4
            Text {
                id: vtabLabel
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: vtab.title
                font.family: Theme.fontFamily
                font.weight: vtab.selected ? Font.Medium : Font.Normal
                font.pixelSize: 13
                color: vtab.selected ? Theme.bloom : Theme.surfaceVariantText
            }
            Rectangle {
                visible: vtab.badgeCount > 0
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(16, vtabBadgeText.implicitWidth + 8)
                height: 15
                radius: height / 2
                color: Theme.badgeRed
                Text {
                    id: vtabBadgeText
                    textFormat: Text.PlainText
                    anchors.centerIn: parent
                    text: vtab.badgeCount > 99 ? "99+" : String(vtab.badgeCount)
                    font.family: Theme.fontFamily
                    font.weight: Font.DemiBold
                    font.pixelSize: 10
                    color: Theme.textOnColor
                }
            }
        }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: vtab.clicked()
        }
    }

    function focusSearch(): void {
        searchInput.forceActiveFocus();
        searchInput.selectAll();
    }

    function lookupFromInput(): void {
        const q = searchInput.effectiveQuery().trim();
        if (q.length > 0 && (ZaloClient.looksLikePhone(q) || q.startsWith("@")))
            ZaloClient.lookupSidebarUser(q);
    }

    Shortcut {
        sequences: ZaloClient.shortcuts.keys("chat.search")
        enabled: root.visible && mainWindow.shortcutsLive
        onActivated: root.focusSearch()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 64
            color: "transparent"

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 12
                spacing: 4

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 40
                    radius: Theme.shapeControl
                    color: searchInput.activeFocus ? Theme.surfaceHighest : Theme.surfaceHigh
                    border.color: searchInput.activeFocus ? Theme.primary : "transparent"
                    border.width: searchInput.activeFocus ? 2 : 0

                    MouseArea {
                        objectName: "sidebarSearchBox"
                        anchors.fill: parent
                        cursorShape: Qt.IBeamCursor
                        acceptedButtons: Qt.LeftButton
                        onPressed: searchInput.forceActiveFocus()
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        spacing: 8

                        ZIcon {
                            name: "search"
                            size: 18
                            color: Theme.surfaceVariantText

                            Rectangle {
                                objectName: "hiddenUnreadDot"
                                visible: ZaloClient.hiddenUnread
                                anchors.top: parent.top
                                anchors.right: parent.right
                                anchors.topMargin: -2
                                anchors.rightMargin: -3
                                width: 7
                                height: 7
                                radius: 3.5
                                color: Theme.badgeRed
                            }
                        }

                        TextInput {
                            id: searchInput
                            objectName: "sidebarSearchInput"
                            ZEditMenu {
                                id: searchInputEditMenu
                                target: searchInput
                            }
                            TapHandler {
                                acceptedButtons: Qt.RightButton
                                onTapped: (point) => searchInputEditMenu.openAt(point.position)
                            }
                            Layout.fillWidth: true
                            color: Theme.surfaceText
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.typeBodyMedium
                            clip: true
                            function effectiveQuery(): string {
                                if (!searchInput.preeditText || searchInput.preeditText.length === 0) return searchInput.text;
                                const pos = Math.max(0, Math.min(searchInput.cursorPosition, searchInput.text.length));
                                return searchInput.text.substring(0, pos) + searchInput.preeditText + searchInput.text.substring(pos);
                            }
                            function syncQuery(): void {
                                const q = searchInput.effectiveQuery();
                                ZaloClient.clearSidebarLookup();
                                if (q.length === 0) {
                                    searchDebounce.stop();
                                    ZaloClient.conversationModel.setSearchFilter("");
                                    ZaloClient.messageSearch.setQuery("");
                                    ZaloClient.peopleSearch.setQuery("");
                                    ZaloClient.hiddenSearch.setQuery("");
                                    ZaloClient.fileSearch.setQuery("");
                                } else {
                                    searchDebounce.restart();
                                }
                            }
                            onTextChanged: syncQuery()
                            onPreeditTextChanged: syncQuery()
                            Keys.onReturnPressed: function(event) {
                                event.accepted = true;
                                Qt.inputMethod.commit();
                                syncQuery();
                                root.lookupFromInput();
                            }
                            Keys.onEnterPressed: function(event) {
                                event.accepted = true;
                                Qt.inputMethod.commit();
                                syncQuery();
                                root.lookupFromInput();
                            }
                            Timer {
                                id: searchDebounce
                                interval: 150
                                onTriggered: {
                                    const q = searchInput.effectiveQuery();
                                    ZaloClient.conversationModel.setSearchFilter(q);
                                    ZaloClient.messageSearch.setQuery(q);
                                    ZaloClient.peopleSearch.setQuery(q);
                                    ZaloClient.hiddenSearch.setQuery(q);
                                    ZaloClient.fileSearch.setQuery(q);
                                }
                            }
                            onActiveFocusChanged: if (activeFocus && ZaloClient.hiddenUnread) ZaloClient.dismissHiddenUnread()
                            Keys.onEscapePressed: { Qt.inputMethod.reset(); text = ""; focus = false; }

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                                text: I18n.t("Tìm kiếm", "Search")
                                color: Theme.surfaceVariantText
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.typeBodyMedium
                                visible: !searchInput.text && !searchInput.preeditText && !searchInput.activeFocus
                            }
                        }

                        Rectangle {
                            objectName: "sidebarSearchClear"
                            Layout.preferredWidth: 24
                            Layout.preferredHeight: 24
                            radius: width / 2
                            visible: searchInput.text.length > 0 || searchInput.preeditText.length > 0
                            color: clearSearchMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : "transparent"

                            ZIcon {
                                anchors.centerIn: parent
                                name: "close"
                                size: 14
                                color: Theme.surfaceVariantText
                            }

                            MouseArea {
                                id: clearSearchMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                ToolTip.visible: containsMouse
                                ToolTip.delay: 400
                                ToolTip.text: I18n.t("Xóa tìm kiếm", "Clear search")
                                onClicked: {
                                    Qt.inputMethod.reset();
                                    searchInput.text = "";
                                    searchInput.focus = false;
                                }
                            }
                        }
                    }

                    Text {
                        anchors.right: parent.right
                        anchors.rightMargin: 14
                        anchors.verticalCenter: parent.verticalCenter
                        textFormat: Text.PlainText
                        text: ((ZaloClient.shortcuts.keys("chat.search")[0] || "Ctrl+K").replace("+", " "))
                        color: Theme.surfaceVariantText
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.typeBodyMedium
                        visible: !searchInput.text && !searchInput.preeditText && !searchInput.activeFocus
                    }
                }

                Rectangle {
                    Layout.preferredWidth: 32
                    Layout.preferredHeight: 32
                    radius: width / 2
                    color: addFriendMouse.containsMouse ? (Theme.stateLayer(Theme.surfaceText, Theme.stateHover)) : ThemeManager.hoverClearColor
                    Behavior on color { ColorAnimation { duration: 140 } }
                    scale: addFriendMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                    Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                    ZIcon {
                        anchors.centerIn: parent
                        name: "user_add"
                        size: 18
                        color: Theme.surfaceText
                    }

                    MouseArea {
                        id: addFriendMouse
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        hoverEnabled: true
                        ToolTip.visible: containsMouse
                        ToolTip.text: I18n.t("Thêm bạn", "Add friend")
                        onClicked: ZaloClient.openAddFriend()
                    }
                }

                Rectangle {
                    Layout.preferredWidth: 32
                    Layout.preferredHeight: 32
                    radius: width / 2
                    color: addGroupMouse.containsMouse ? (Theme.stateLayer(Theme.surfaceText, Theme.stateHover)) : ThemeManager.hoverClearColor
                    Behavior on color { ColorAnimation { duration: 140 } }
                    scale: addGroupMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                    Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                    ZIcon {
                        anchors.centerIn: parent
                        name: "group_add"
                        size: 18
                        color: Theme.surfaceText
                    }

                    MouseArea {
                        id: addGroupMouse
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        hoverEnabled: true
                        ToolTip.visible: containsMouse && !groupMenu.visible
                        ToolTip.text: I18n.t("Nhóm", "Groups")
                        onClicked: groupMenu.open()
                    }

                    ZPopup {
                        id: groupMenu
                        y: parent.height + 4
                        x: parent.width - width
                        width: 240
                        padding: 8
                        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                        background: Rectangle {
                            color: Theme.surface
                            radius: Theme.shapeMedium
                            border.color: Theme.outlineVariant
                        }
                        contentItem: ColumnLayout {
                            spacing: 2
                            ZMenuRow {
                                icon: "group_add"
                                label: I18n.t("Tạo nhóm", "Create group")
                                onTriggered: { groupMenu.close(); ZaloClient.openCreateGroup(); }
                            }
                            ZMenuRow {
                                icon: "link"
                                label: I18n.t("Tham gia nhóm bằng link", "Join a group by link")
                                onTriggered: { groupMenu.close(); ZaloClient.groupAdmin.openJoin(""); }
                            }
                        }
                    }
                }
            }
        }

        Item {
            id: tabBar
            Layout.fillWidth: true
            readonly property real controlsWidth: labelFilterButton.width + Theme.dp(4) + typeFilterButton.width + Theme.dp(10)
            readonly property bool controlsBelow: tabRow.implicitWidth > width - Theme.dp(14) - Theme.dp(6) - controlsWidth
            Layout.preferredHeight: controlsBelow ? Theme.dp(66) : Theme.dp(36)

            Flickable {
                anchors.left: parent.left
                anchors.leftMargin: Theme.dp(14)
                anchors.right: tabBar.controlsBelow ? parent.right : labelFilterButton.left
                anchors.rightMargin: tabBar.controlsBelow ? Theme.dp(14) : Theme.dp(6)
                anchors.top: parent.top
                height: Theme.dp(36)
                clip: true
                contentWidth: tabRow.implicitWidth
                contentHeight: height
                flickableDirection: Flickable.HorizontalFlick
                boundsBehavior: Flickable.StopAtBounds
                interactive: contentWidth > width

                Row {
                    id: tabRow
                    height: parent.height
                    spacing: 10

                ViewCategoryTab {
                    categoryKey: ""
                    title: ZaloClient.splitPriorityInbox ? I18n.t("Ưu tiên", "Priority") : I18n.t("Tất cả", "All")
                }

                ViewCategoryTab {
                    categoryKey: "unread"
                    title: I18n.t("Chưa đọc", "Unread")
                }

                ViewTab {
                    viewKey: "direct"
                    title: I18n.t("Nhắn tôi", "Direct")
                    onClicked: ZaloClient.conversationModel.setViewMode("direct")
                }

                ViewTab {
                    visible: ZaloClient.splitPriorityInbox
                    viewKey: "archived"
                    title: I18n.t("Khác", "Other")
                    badgeCount: ZaloClient.conversationModel.archivedUnreadCount
                    onClicked: ZaloClient.conversationModel.setViewMode("archived")
                }
                }
            }

            Rectangle {
                id: labelFilterButton
                objectName: "labelFilterButton"
                anchors.right: typeFilterButton.left
                anchors.rightMargin: Theme.dp(4)
                y: tabBar.controlsBelow ? Theme.dp(36) + Math.round((Theme.dp(30) - height) / 2) : Math.round((tabBar.height - height) / 2)
                readonly property bool hasCurrent: currentText.length > 0
                readonly property string currentText: labelFilterButton.labelField(ZaloClient.conversationModel.labelFilter, "text")
                readonly property string currentColor: labelFilterButton.labelField(ZaloClient.conversationModel.labelFilter, "color")
                function labelField(id: int, key: string): string {
                    if (id === 0) return "";
                    const list = ZaloClient.labels.labels;
                    for (let i = 0; i < list.length; ++i) if (list[i].id === id) return String(list[i][key] || "");
                    return "";
                }
                height: 26
                width: labelFilterRow.implicitWidth + 14
                radius: Theme.shapeLarge
                color: labelFilterMouse.containsMouse || (typeFilterMenu.opened && root.filterMode === "label")
                       ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor

                Row {
                    id: labelFilterRow
                    anchors.centerIn: parent
                    spacing: 4

                    Rectangle {
                        visible: labelFilterButton.hasCurrent
                        anchors.verticalCenter: parent.verticalCenter
                        width: 7
                        height: 7
                        radius: 3.5
                        color: labelFilterButton.hasCurrent ? labelFilterButton.currentColor : "transparent"
                    }

                    ZIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "tag"
                        size: 15
                        color: labelFilterButton.hasCurrent
                               ? (labelFilterButton.currentColor || Theme.zaloBlue)
                               : (labelFilterMouse.containsMouse ? Theme.zaloBlue : Theme.surfaceVariantText)
                    }
                }

                MouseArea {
                    id: labelFilterMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    ToolTip.visible: labelFilterMouse.containsMouse
                    ToolTip.delay: 350
                    ToolTip.text: labelFilterButton.hasCurrent
                                  ? (I18n.t("Thẻ: ", "Label: ") + labelFilterButton.currentText)
                                  : I18n.t("Phân loại thẻ", "Filter by label")
                    onClicked: root.openFilterMenu("label")
                    onContainsMouseChanged: {
                        if (containsMouse) {
                            labelOpenTimer.restart();
                        } else {
                            labelOpenTimer.stop();
                            if (!typeFilterMouse.containsMouse && !filterMenuHover.hovered) filterLeaveTimer.restart();
                        }
                    }
                }
            }

            Rectangle {
                id: typeFilterButton
                objectName: "typeFilterButton"
                anchors.right: parent.right
                anchors.rightMargin: Theme.dp(10)
                y: tabBar.controlsBelow ? Theme.dp(36) + Math.round((Theme.dp(30) - height) / 2) : Math.round((tabBar.height - height) / 2)
                width: typeFilterRow.implicitWidth + Theme.dp(14)
                height: Theme.dp(26)
                radius: height / 2
                readonly property string currentType: ZaloClient.conversationModel.typeFilter
                readonly property bool hasCurrent: currentType !== "all"
                color: (typeFilterMenu.opened && root.filterMode === "type") ? Theme.secondaryContainer
                     : (hasCurrent ? Theme.secondaryContainer
                     : (typeFilterMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor))

                Row {
                    id: typeFilterRow
                    anchors.centerIn: parent
                    spacing: 4

                    ZIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "filter"
                        size: 17
                        color: typeFilterButton.hasCurrent || typeFilterMouse.containsMouse
                               ? Theme.surfaceText : Theme.surfaceVariantText
                    }
                }

                MouseArea {
                    id: typeFilterMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    ToolTip.visible: typeFilterMouse.containsMouse
                    ToolTip.delay: 350
                    ToolTip.text: typeFilterButton.currentType === "group"
                                  ? I18n.t("Phân loại hội thoại: Chỉ hội thoại nhóm", "Conversation filter: Groups only")
                                  : (typeFilterButton.currentType === "direct"
                                     ? I18n.t("Phân loại hội thoại: Chỉ hội thoại cá nhân", "Conversation filter: Direct chats only")
                                     : (typeFilterButton.currentType === "friend"
                                        ? I18n.t("Phân loại hội thoại: Chỉ hội thoại bạn bè", "Conversation filter: Friends only")
                                        : (typeFilterButton.currentType === "stranger"
                                           ? I18n.t("Phân loại hội thoại: Chỉ hội thoại người lạ", "Conversation filter: Strangers only")
                                           : I18n.t("Phân loại hội thoại", "Filter conversations"))))
                    onClicked: root.openFilterMenu("type")
                    onContainsMouseChanged: {
                        if (containsMouse) root.openFilterMenu("type");
                        else if (!labelFilterMouse.containsMouse && !filterMenuHover.hovered) filterLeaveTimer.restart();
                    }
                }

                ZPopup {
                    id: typeFilterMenu
                    objectName: "typeFilterMenu"
                    width: Math.min(root.width - 16, Math.min(Theme.dp(360), Math.max(Theme.dp(230), Math.max(labelFilterCol.implicitWidth, typeFilterCol.implicitWidth) + Theme.dp(12))))
                    height: Math.min(Math.max(labelFilterCol.implicitHeight, typeFilterCol.implicitHeight) + 24, Math.max(120, root.height - 32))
                    padding: 8
                    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                    onOpened: root.placeFilterMenu(typeFilterMenu, typeFilterButton)
                    onHeightChanged: if (opened) root.placeFilterMenu(typeFilterMenu, typeFilterButton)
                    onWidthChanged: if (opened) root.placeFilterMenu(typeFilterMenu, typeFilterButton)
                    background: Rectangle { color: Theme.surface; radius: Theme.shapeMedium; border.color: Theme.outlineVariant }
                    contentItem: Flickable {
                        clip: true
                        contentWidth: width
                        contentHeight: Math.max(labelFilterCol.implicitHeight, typeFilterCol.implicitHeight)
                        boundsBehavior: Flickable.StopAtBounds
                        HoverHandler {
                            id: filterMenuHover
                            onHoveredChanged: if (!hovered && !labelFilterMouse.containsMouse && !typeFilterMouse.containsMouse)
                                                  filterLeaveTimer.restart()
                        }

                        ColumnLayout {
                            id: labelFilterCol
                            visible: root.filterMode === "label"
                            width: parent.width
                            spacing: 2
                            LabelMenuRow {
                                labelText: I18n.t("Tất cả hội thoại", "All conversations")
                                checked: ZaloClient.conversationModel.labelFilter === 0
                                onTriggered: { ZaloClient.conversationModel.setLabelFilter(0); typeFilterMenu.close(); }
                            }
                            Repeater {
                                model: typeFilterMenu.opened ? ZaloClient.labels.labels : []
                                LabelMenuRow {
                                    id: labelRow
                                    required property string color
                                    required property string text
                                    required property int id
                                    readonly property int labelId: id || 0
                                    dotColor: labelRow.color || ""
                                    labelText: labelRow.text || ""
                                    checked: ZaloClient.conversationModel.labelFilter === labelRow.labelId
                                    onTriggered: { ZaloClient.conversationModel.setLabelFilter(labelRow.labelId); typeFilterMenu.close(); }
                                }
                            }
                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; Layout.topMargin: 3; Layout.bottomMargin: 3; color: Theme.outlineVariant }
                            ZMenuRow {
                                icon: "edit"
                                label: I18n.t("Quản lý thẻ phân loại", "Manage labels")
                                onTriggered: { typeFilterMenu.close(); ZaloClient.labels.manageOpen = true; }
                            }
                        }

                        ColumnLayout {
                            id: typeFilterCol
                            visible: root.filterMode === "type"
                            width: parent.width
                            spacing: 2
                            LabelMenuRow {
                                labelText: I18n.t("Tất cả hội thoại", "All conversations")
                                checked: typeFilterButton.currentType === "all"
                                onTriggered: { ZaloClient.conversationModel.setTypeFilter("all"); typeFilterMenu.close(); }
                            }
                            LabelMenuRow {
                                objectName: "typeFilterGroup"
                                labelText: I18n.t("Chỉ hội thoại nhóm", "Groups only")
                                checked: typeFilterButton.currentType === "group"
                                onTriggered: { ZaloClient.conversationModel.setTypeFilter("group"); typeFilterMenu.close(); }
                            }
                            LabelMenuRow {
                                labelText: I18n.t("Chỉ hội thoại cá nhân", "Direct chats only")
                                checked: typeFilterButton.currentType === "direct"
                                onTriggered: { ZaloClient.conversationModel.setTypeFilter("direct"); typeFilterMenu.close(); }
                            }
                            LabelMenuRow {
                                objectName: "typeFilterFriend"
                                labelText: I18n.t("Chỉ hội thoại bạn bè", "Friends only")
                                checked: typeFilterButton.currentType === "friend"
                                onTriggered: { ZaloClient.conversationModel.setTypeFilter("friend"); typeFilterMenu.close(); }
                            }
                            LabelMenuRow {
                                objectName: "typeFilterStranger"
                                labelText: I18n.t("Chỉ hội thoại người lạ", "Strangers only")
                                checked: typeFilterButton.currentType === "stranger"
                                onTriggered: { ZaloClient.conversationModel.setTypeFilter("stranger"); typeFilterMenu.close(); }
                            }
                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; Layout.topMargin: 3; Layout.bottomMargin: 3; color: ThemeManager.borderColor }
                            ZMenuRow {
                                objectName: "markAllReadRow"
                                enabled: ZaloClient.conversationModel.totalUnreadCount > 0
                                icon: "check"
                                label: I18n.t("Đánh dấu tất cả đã đọc", "Mark all as read")
                                onTriggered: { typeFilterMenu.close(); markAllReadDialog.open(); }
                            }
                        }
                    }
                }
            }
        }


        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? 28 : 0
            visible: ZaloClient.isOfflineMode || (ZaloClient.isLoggedIn && (!ZaloClient.isConnected || ZaloClient.isSyncing))
            color: ZaloClient.isConnected ? (ThemeManager.infoBackgroundColor)
                                          : (ThemeManager.warningBackgroundColor)

            Text {
                anchors.centerIn: parent
                width: parent.width - 24
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: ZaloClient.isOfflineMode
                      ? I18n.t("Ngoại tuyến · đang xem tin đã lưu trên máy", "Offline · showing messages saved on this computer")
                      : ZaloClient.isConnected ? I18n.t("Đang đồng bộ tin nhắn...", "Syncing messages...")
                                               : I18n.t("Đang kết nối máy chủ...", "Connecting to server...")
                font.family: Theme.fontFamily
                font.pixelSize: 11
                color: Theme.surfaceText
            }
        }

        Rectangle {
            id: sidebarQuickLookupCard
            objectName: "sidebarQuickLookupCard"
            visible: root.lookupEligible
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            Layout.topMargin: 6
            Layout.bottomMargin: 4
            implicitHeight: lookupCardCol.implicitHeight + 20
            radius: Theme.shapeMedium
            color: ThemeManager.cardBackgroundColor
            border.color: ZaloClient.sidebarLookupHasResult ? Theme.zaloBlue : ThemeManager.borderColor
            border.width: 1

            readonly property bool phoneQuery: ZaloClient.looksLikePhone(root.trimmedSearchQuery)

            ColumnLayout {
                id: lookupCardCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.margins: 10
                spacing: 8

                RowLayout {
                    visible: !ZaloClient.sidebarLookupHasResult && !ZaloClient.sidebarLookupBusy
                    Layout.fillWidth: true
                    spacing: 8

                    Rectangle {
                        Layout.preferredWidth: 32
                        Layout.preferredHeight: 32
                        radius: Theme.shapeSmall
                        color: Theme.zaloBlueLight

                        ZIcon {
                            anchors.centerIn: parent
                            name: sidebarQuickLookupCard.phoneQuery ? "phone" : "user"
                            size: 16
                            color: Theme.zaloBlueTonalText
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1

                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            text: sidebarQuickLookupCard.phoneQuery
                                  ? I18n.t("Tìm số điện thoại trên Zalo", "Find phone on Zalo")
                                  : I18n.t("Tìm tên người dùng trên Zalo", "Find username on Zalo")
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.typeLabelMedium
                            font.weight: Font.DemiBold
                            color: ThemeManager.textColor
                        }

                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            text: root.trimmedSearchQuery
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.typeLabelSmall
                            color: ThemeManager.secondaryTextColor
                        }
                    }

                    ZButton {
                        objectName: "sidebarLookupTriggerButton"
                        variant: "tonal"
                        small: true
                        implicitHeight: 28
                        text: I18n.t("Tìm", "Find")
                        onClicked: ZaloClient.lookupSidebarUser(root.trimmedSearchQuery)
                    }
                }

                RowLayout {
                    visible: ZaloClient.sidebarLookupBusy
                    Layout.fillWidth: true
                    spacing: 8

                    BusyIndicator {
                        Layout.preferredWidth: 20
                        Layout.preferredHeight: 20
                        running: ZaloClient.sidebarLookupBusy && root.windowShowing
                    }

                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        text: I18n.t("Đang tìm trên Zalo…", "Searching on Zalo…")
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.typeLabelMedium
                        color: ThemeManager.secondaryTextColor
                    }
                }

                Text {
                    visible: ZaloClient.sidebarLookupError.length > 0 && !ZaloClient.sidebarLookupBusy
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: ZaloClient.sidebarLookupError
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.typeLabelSmall
                    color: Theme.badgeRed
                }

                RowLayout {
                    visible: ZaloClient.sidebarLookupHasResult
                    Layout.fillWidth: true
                    spacing: 10

                    ZAvatar {
                        size: 38
                        avatarUrl: ZaloClient.sidebarLookupUser.avatar || ""
                        name: ZaloClient.sidebarLookupUser.name || ""
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            text: ZaloClient.sidebarLookupUser.name || ""
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.typeBodyMedium
                            font.weight: Font.DemiBold
                            color: ThemeManager.textColor
                        }

                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            text: ZaloClient.sidebarLookupUser.isFriend
                                  ? I18n.t("Bạn bè", "Friend")
                                  : ((ZaloClient.sidebarLookupUser.subtitle || "").length > 0
                                     ? ZaloClient.sidebarLookupUser.subtitle
                                     : I18n.t("Người dùng Zalo", "Zalo user"))
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.typeLabelSmall
                            color: ThemeManager.secondaryTextColor
                        }
                    }

                    ZButton {
                        variant: "primary"
                        small: true
                        implicitHeight: 28
                        text: I18n.t("Nhắn tin", "Chat")
                        onClicked: {
                            ZaloClient.openConversationWithContact(
                                ZaloClient.sidebarLookupUser.uid,
                                ZaloClient.sidebarLookupUser.name,
                                ZaloClient.sidebarLookupUser.avatar
                            );
                            searchInput.text = "";
                        }
                    }

                    Rectangle {
                        Layout.preferredWidth: 28
                        Layout.preferredHeight: 28
                        radius: 14
                        color: lookupProfileMouse.containsMouse ? ThemeManager.hoverColor : ThemeManager.hoverClearColor
                        ZIcon {
                            anchors.centerIn: parent
                            name: "user"
                            size: 16
                            color: ThemeManager.secondaryTextColor
                        }
                        MouseArea {
                            id: lookupProfileMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse
                            ToolTip.text: I18n.t("Xem hồ sơ", "View profile")
                            onClicked: ZaloClient.viewProfile(ZaloClient.sidebarLookupUser.uid)
                        }
                    }
                }
            }
        }

        Text {
            visible: !root.searching && ZaloClient.replyLater.length > 0
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.topMargin: 8
            Layout.bottomMargin: 4
            text: I18n.t("Trả lời sau (%1)", "Reply later (%1)").arg(ZaloClient.replyLater.length)
            font.family: Theme.fontFamily
            font.pixelSize: 13
            font.weight: Font.Medium
            color: Theme.surfaceText
        }
        Text {
            visible: !root.searching && ZaloClient.replyLater.length === 0
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            Layout.topMargin: 8
            Layout.bottomMargin: 4
            objectName: "replyLaterEmptyHint"
            text: I18n.t("Trả lời sau: bấm đồng hồ trên tin để lưu", "Reply later: click the clock on a message")
            font.family: Theme.fontFamily
            font.pixelSize: 12
            color: Theme.surfaceVariantText
            elide: Text.ElideRight
        }
        ColumnLayout {
            visible: !root.searching && ZaloClient.replyLater.length > 0
            Layout.fillWidth: true
            spacing: 2
            Repeater {
                model: ZaloClient.replyLater
                delegate: Rectangle {
                    id: laterRow
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.leftMargin: 8
                    Layout.rightMargin: 8
                    implicitHeight: 56
                    radius: Theme.shapeMedium
                    color: laterHover.hovered ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                    HoverHandler { id: laterHover }
                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: ZaloClient.openMessageFromSearch(laterRow.modelData.convId, laterRow.modelData.msgId)
                    }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        spacing: 8
                        ZAvatar {
                            size: 36
                            avatarUrl: laterRow.modelData.avatar || ""
                            name: laterRow.modelData.convName || ""
                            isGroup: !!laterRow.modelData.isGroup
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                Layout.fillWidth: true
                                text: laterRow.modelData.convName || ""
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                color: Theme.surfaceText
                            }
                            Text {
                                Layout.fillWidth: true
                                text: (laterRow.modelData.senderName && laterRow.modelData.senderName.length > 0
                                       ? laterRow.modelData.senderName + ": " : "") + (laterRow.modelData.text || "")
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                maximumLineCount: 1
                                font.family: Theme.fontFamily
                                font.pixelSize: 12
                                color: Theme.surfaceVariantText
                            }
                        }
                        Rectangle {
                            Layout.preferredWidth: 24
                            Layout.preferredHeight: 24
                            radius: Theme.shapeSmall
                            color: laterRemoveMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                            ZIcon { anchors.centerIn: parent; name: "close"; size: 14; color: Theme.surfaceVariantText }
                            MouseArea {
                                id: laterRemoveMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                ToolTip.visible: containsMouse
                                ToolTip.delay: 350
                                ToolTip.text: I18n.t("Bỏ khỏi trả lời sau", "Remove from reply later")
                                onClicked: ZaloClient.removeReplyLater(laterRow.modelData.msgId)
                            }
                        }
                    }
                }
            }
        }

        Text {
            visible: root.searching && ZaloClient.hiddenSearch.count > 0
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.topMargin: 8
            Layout.bottomMargin: 4
            text: I18n.t("Trò chuyện ẩn", "Hidden conversations")
            font.family: Theme.fontFamily
            font.pixelSize: 13
            font.weight: Font.Medium
            color: Theme.surfaceText
        }
        ListView {
            id: hiddenHitList
            objectName: "hiddenHitList"
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            visible: root.searching && ZaloClient.hiddenSearch.count > 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.maximumHeight: convList.count > 0 || ZaloClient.peopleSearch.count > 0 || ZaloClient.messageSearch.count > 0
                                  ? Math.min(hiddenHitList.contentHeight, 64 * 4) : Number.POSITIVE_INFINITY
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: ZaloClient.hiddenSearch
            delegate: Rectangle {
                id: hiddenRow
                required property string convId
                required property string convName
                required property string avatar
                required property bool isGroup
                required property string text
                width: ListView.view.width
                height: 64
                color: hiddenHover.hovered ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                HoverHandler { id: hiddenHover }
                TapHandler {
                    acceptedButtons: Qt.LeftButton
                    onTapped: ZaloClient.openHiddenConversation(hiddenRow.convId, "")
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: (point) => root.openConvMenuFor(hiddenRow.convId, true,
                                                              hiddenRow.mapToItem(root, point.position.x, point.position.y))
                }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 12
                    spacing: 8
                    ZAvatar {
                        size: 40
                        avatarUrl: hiddenRow.avatar
                        name: hiddenRow.convName
                        isGroup: hiddenRow.isGroup
                        memberAvatars: hiddenRow.isGroup ? ZaloClient.groupComposite(hiddenRow.convId) : []
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: hiddenRow.convName
                            elide: Text.ElideRight
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Medium
                            color: Theme.surfaceText
                        }
                        Text {
                            Layout.fillWidth: true
                            text: hiddenRow.text
                            textFormat: Text.PlainText
                            maximumLineCount: 1
                            elide: Text.ElideRight
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            color: Theme.surfaceVariantText
                        }
                    }
                }
            }
        }

        Text {
            visible: root.searching && convList.count > 0
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.topMargin: 8
            Layout.bottomMargin: 4
            text: I18n.t("Trò chuyện (%1)", "Chats (%1)").arg(convList.count)
            font.family: Theme.fontFamily
            font.pixelSize: 13
            font.weight: Font.Medium
            color: Theme.surfaceText
        }

        ListView {
            id: convList
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            visible: convList.count > 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.maximumHeight: root.searching && (ZaloClient.peopleSearch.count > 0 || ZaloClient.messageSearch.count > 0)
                                  ? Math.min(convList.contentHeight, 72 * 4) : Number.POSITIVE_INFINITY
            clip: true
            model: ZaloClient.conversationModel
            spacing: 0
            reuseItems: true
            cacheBuffer: 300
            highlightFollowsCurrentItem: false
            highlightMoveDuration: 0
            highlightResizeDuration: 0

            property string highlightConvId: ""
            property string lastSelectedId: ""
            property real selectionY: 0
            property real selectionHeight: 62
            property bool selectionVisible: false
            property bool selectionAnimate: false

            function setSelection(convId: string, y: real, h: real): void {
                if (!convId || h < 8) return;
                selectionAnimate = lastSelectedId.length > 0 && lastSelectedId !== convId;
                highlightConvId = convId;
                lastSelectedId = convId;
                selectionY = y;
                selectionHeight = h;
                selectionVisible = true;
            }

            function clearSelection(convId: string): void {
                if (highlightConvId === convId) {
                    selectionVisible = false;
                    highlightConvId = "";
                }
            }

            highlight: Rectangle {
                x: 8
                width: Math.max(0, convList.width - 16)
                y: convList.selectionY
                height: convList.selectionHeight
                radius: Theme.shapeMedium
                color: Theme.primary
                opacity: convList.selectionVisible ? 1 : 0
                Behavior on y {
                    enabled: !Theme.reduceMotion && convList.selectionAnimate && !convList.moving
                    NumberAnimation {
                        duration: Theme.motionStandard
                        easing.type: Theme.easingSpring
                        easing.overshoot: Theme.springOvershoot
                    }
                }
                Behavior on height {
                    enabled: !Theme.reduceMotion && convList.selectionAnimate && !convList.moving
                    NumberAnimation { duration: Theme.motionFast; easing.type: Theme.easingStandard }
                }
            }

            header: Item {
                width: convList.width
                height: (!root.searching && root.pinnedCount > 0) ? 30 : 0
                visible: height > 0
                clip: true

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: 4

                    Text {
                        text: I18n.t("Đã ghim", "Pinned")
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        color: Theme.surfaceVariantText
                    }
                    Text {
                        textFormat: Text.PlainText
                        text: root.pinnedCount
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        color: Theme.surfaceVariantText
                    }
                    ZIcon {
                        name: "chevron_down"
                        size: 14
                        color: Theme.surfaceVariantText
                        rotation: ZaloClient.pinnedSectionCollapsed ? -90 : 0
                        Behavior on rotation {
                            enabled: !Theme.reduceMotion
                            NumberAnimation { duration: Theme.motionFast; easing.type: Theme.easingStandard }
                        }
                    }
                    Item { Layout.fillWidth: true }
                }
                MouseArea {
                    id: pinnedHeaderMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    ToolTip.visible: containsMouse
                    ToolTip.delay: 350
                    ToolTip.text: ZaloClient.pinnedSectionCollapsed
                                  ? I18n.t("Mở rộng mục đã ghim", "Expand pinned chats")
                                  : I18n.t("Thu gọn mục đã ghim", "Collapse pinned chats")
                    onClicked: ZaloClient.pinnedSectionCollapsed = !ZaloClient.pinnedSectionCollapsed
                }
            }

            property bool pinnedToTop: true
            onMovementEnded: convList.pinnedToTop = convList.atYBeginning
            Connections {
                target: ZaloClient.conversationModel
                function onRowsMoved(parent: var, start: int, end: int, destination: var, row: int) {
                    if (row === 0 && convList.pinnedToTop) Qt.callLater(() => convList.positionViewAtBeginning());
                }
                function onRowsInserted(parent: var, first: int, last: int) {
                    if (first === 0 && convList.pinnedToTop) Qt.callLater(() => convList.positionViewAtBeginning());
                }
            }

            property double now: Date.now()
            Timer {
                interval: 60000
                running: convList.visible && root.windowShowing
                repeat: true
                onTriggered: convList.now = Date.now()
            }

            function relativeTime(ts: real, fallback: string): string {
                if (!ts || ts < 946684800000) return fallback || "";
                var lang = I18n.currentLanguage;
                var diffMin = Math.floor((convList.now - ts) / 60000);
                if (diffMin < 1) return I18n.t("Vừa xong", "Now");
                if (diffMin < 60) return diffMin + I18n.t(" phút", " min");
                var diffHour = Math.floor(diffMin / 60);
                if (diffHour < 24) return diffHour + I18n.t(" giờ", " h");
                var diffDay = Math.floor(diffHour / 24);
                if (diffDay < 7) return diffDay + I18n.t(" ngày", " d");
                var d = new Date(ts);
                return ("0" + d.getDate()).slice(-2) + "/" + ("0" + (d.getMonth() + 1)).slice(-2);
            }

            delegate: ColumnLayout {
                id: itemDelegate
                required property string id
                required property string name
                required property string avatarUrl
                required property bool isOnline
                required property bool isGroup
                required property int memberCount
                required property var memberAvatars
                required property int unreadCount
                required property bool hasUnreadMention
                required property bool isPinned
                required property bool isMuted
                required property bool isHidden
                required property bool isOfficial
                required property bool isTyping
                required property string draft
                required property string lastMessage
                required property string senderPrefix
                required property string tag
                required property string tagColor
                required property double lastTs
                required property string timestamp
                required property int labelId
                required property int index
                readonly property bool selectedConv: ZaloClient.currentConversationId === itemDelegate.id
                readonly property bool sectioned: !root.searching
                readonly property bool pinnedHidden: sectioned && isPinned
                    && (ZaloClient.pinnedSectionCollapsed || (!ZaloClient.pinnedSectionExpanded && index >= 3))
                readonly property bool showMoreRow: sectioned && isPinned && index === 2 && root.pinnedCount > 3
                    && !ZaloClient.pinnedSectionExpanded && !ZaloClient.pinnedSectionCollapsed
                readonly property bool recentHeaderRow: sectioned && !isPinned && index === root.pinnedCount

                function syncSelection(): void {
                    if (selectedConv) {
                        const p = rowSurface.mapToItem(convList.contentItem, 0, 0);
                        if (pinnedHidden) convList.clearSelection(itemDelegate.id);
                        else {
                            convList.currentIndex = itemDelegate.index;
                            convList.setSelection(itemDelegate.id, p.y, rowSurface.height);
                        }
                    } else {
                        convList.clearSelection(itemDelegate.id);
                    }
                }
                onSelectedConvChanged: syncSelection()
                onPinnedHiddenChanged: if (selectedConv) syncSelection()
                Component.onCompleted: if (selectedConv) syncSelection()
                Component.onDestruction: if (selectedConv) convList.clearSelection(itemDelegate.id)

                width: convList.width
                spacing: 0

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: itemDelegate.recentHeaderRow ? 30 : 0
                    visible: itemDelegate.recentHeaderRow
                    clip: true
                    color: "transparent"

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 16
                        anchors.verticalCenter: parent.verticalCenter
                        text: I18n.t("Gần đây", "Recent")
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        color: Theme.surfaceVariantText
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: itemDelegate.pinnedHidden ? 0 : 64
                    clip: true
                    color: "transparent"

                Rectangle {
                    id: rowSurface
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    anchors.topMargin: 1
                    anchors.bottomMargin: 1
                    radius: Theme.shapeMedium
                    color: "transparent"

                    Rectangle {
                        anchors.fill: parent
                        radius: rowSurface.radius
                        color: Theme.stateLayer(Theme.surfaceText, Theme.stateHover)
                        opacity: !itemDelegate.selectedConv && mouseArea.containsMouse ? 1 : 0
                        visible: opacity > 0
                        Behavior on opacity { NumberAnimation { duration: Theme.motionFast } }
                    }
                }

                MouseArea {
                    id: mouseArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onClicked: function(mouse) {
                        if (mouse.button === Qt.RightButton) {
                            root.openConvMenu(itemDelegate.id, itemDelegate.isPinned, itemDelegate.isMuted, itemDelegate.unreadCount > 0,
                                              ZaloClient.isMarkedUnread(itemDelegate.id), itemDelegate.labelId, false,
                                              mouseArea.mapToItem(root, mouse.x, mouse.y));
                            return;
                        }
                        if (ZaloClient.needsHiddenPin(itemDelegate.id)) ZaloClient.requestHiddenFlow("open", itemDelegate.id, false);
                        else ZaloClient.selectConversation(itemDelegate.id, itemDelegate.name, itemDelegate.avatarUrl);
                    }
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 12

                    ZAvatar {
                        Layout.alignment: Qt.AlignVCenter
                        size: 40
                        avatarUrl: (itemDelegate.avatarUrl && itemDelegate.avatarUrl.length > 0) ? itemDelegate.avatarUrl : ""
                        name: itemDelegate.name
                        isOnline: itemDelegate.isOnline
                        isInactive: ZaloClient.presenceRevision >= 0 && ZaloClient.isUserInactive(itemDelegate.id)
                        presencePlatform: ZaloClient.presenceRevision >= 0 ? ZaloClient.onlinePlatform(itemDelegate.id) : ""
                        isGroup: itemDelegate.isGroup
                        isVerified: itemDelegate.isOfficial
                        memberCount: itemDelegate.memberCount
                        memberAvatars: itemDelegate.memberAvatars || []
                        showStatusDot: !itemDelegate.isGroup && !itemDelegate.isOfficial
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignVCenter
                        spacing: 4

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 20

                            Text {
                                text: itemDelegate.name && itemDelegate.name.length > 0
                                      ? itemDelegate.name
                                      : (itemDelegate.isGroup ? I18n.t("Nhóm chưa đặt tên", "Unnamed group") : I18n.t("Người dùng Zalo", "Zalo user"))
                                textFormat: Text.PlainText
                                font.family: Theme.fontFamily
                                font.weight: (itemDelegate.unreadCount > 0) ? Font.Medium : Font.Normal
                                font.pixelSize: 14
                                color: itemDelegate.selectedConv ? Theme.primaryText : Theme.surfaceText
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }

                            Rectangle {
                                visible: itemDelegate.tag && itemDelegate.tag.length > 0
                                Layout.preferredWidth: 8
                                Layout.preferredHeight: 8
                                Layout.alignment: Qt.AlignVCenter
                                radius: 4
                                color: (itemDelegate.tagColor && itemDelegate.tagColor.length > 0) ? itemDelegate.tagColor : Theme.primary
                            }

                            Text {
                                visible: text.length > 0
                                textFormat: Text.PlainText
                                text: convList.relativeTime(itemDelegate.lastTs, itemDelegate.timestamp)
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                color: itemDelegate.selectedConv ? Theme.primaryText
                                     : (itemDelegate.unreadCount > 0 ? Theme.surfaceText : Theme.surfaceVariantText)
                                Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 18
                            spacing: 8

                            Text {
                                objectName: "convPreviewText"
                                text: {
                                    // Anti-peeking hides conversation previews until switched off.
                                    if (ZaloClient.antiPeeking || ZaloClient.appLock.locked) return "";
                                    if (itemDelegate.isHidden) return I18n.t("Trò chuyện ẩn", "Hidden conversation");
                                    if (itemDelegate.isTyping) return I18n.t("đang soạn tin...", "typing...");
                                    if (itemDelegate.draft.length > 0 && itemDelegate.id !== ZaloClient.currentConversationId) {
                                        return I18n.t("[Bản nháp] ", "[Draft] ") + itemDelegate.draft.replace(/[\r\n\u2028\u2029]+/g, " ");
                                    }
                                    if (itemDelegate.lastMessage && itemDelegate.lastMessage.length > 0) {
                                        return I18n.localizeNotice((itemDelegate.senderPrefix ? itemDelegate.senderPrefix : "") + itemDelegate.lastMessage)
                                                .replace(/[\r\n\u2028\u2029]+/g, " ");
                                    }
                                    if (itemDelegate.isGroup) {
                                        return itemDelegate.memberCount > 0
                                               ? (itemDelegate.memberCount + I18n.t(" thành viên", " members"))
                                               : I18n.t("Chưa có tin nhắn", "No messages yet");
                                    }
                                    if (itemDelegate.isOnline) {
                                        return I18n.t("Đang hoạt động", "Active now");
                                    }
                                    return I18n.t("Chưa có tin nhắn", "No messages yet");
                                }
                                textFormat: Text.PlainText
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                color: itemDelegate.isTyping ? Theme.onlineGreen
                                     : itemDelegate.selectedConv ? Theme.primaryText
                                     : (itemDelegate.draft.length > 0 && itemDelegate.id !== ZaloClient.currentConversationId) ? Theme.badgeRed
                                     : (!itemDelegate.lastMessage && itemDelegate.isOnline) ? Theme.onlineGreen
                                     : (itemDelegate.unreadCount > 0 ? Theme.surfaceText : Theme.surfaceVariantText)
                                font.weight: Font.Normal
                                elide: Text.ElideRight
                                wrapMode: Text.NoWrap
                                maximumLineCount: 1
                                Layout.fillWidth: true
                            }

                            ZIcon {
                                name: "bell_off"
                                size: 12
                                visible: itemDelegate.isMuted
                                color: Theme.surfaceVariantText
                            }

                            Rectangle {
                                objectName: "mentionBadge"
                                width: 20
                                height: 20
                                radius: 10
                                color: Theme.zaloBlue
                                visible: itemDelegate.hasUnreadMention && itemDelegate.unreadCount > 0
                                Text {
                                    anchors.centerIn: parent
                                    text: "@"
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                    color: "#FFFFFF"
                                }
                            }

                            Rectangle {
                                width: Math.max(unreadBadgeText.implicitWidth + 10, 20)
                                height: 20
                                radius: Theme.shapeMedium
                                color: Theme.badgeRed
                                visible: itemDelegate.unreadCount > 0
                                opacity: itemDelegate.unreadCount > 0 ? 1.0 : 0.0
                                Behavior on opacity { NumberAnimation { duration: 140; easing.type: Theme.easingExpressive } }

                                Text {
                                    id: unreadBadgeText
                                    anchors.centerIn: parent
                                    textFormat: Text.PlainText
                                    text: itemDelegate.unreadCount > 99 ? "99+" : itemDelegate.unreadCount
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 11
                                    font.weight: Font.Medium
                                    color: "#FFFFFF"
                                }
                            }
                        }
                    }
                }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: itemDelegate.showMoreRow ? 28 : 0
                    visible: itemDelegate.showMoreRow
                    clip: true
                    color: "transparent"

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 16
                        anchors.verticalCenter: parent.verticalCenter
                        text: I18n.t("Hiển thị thêm %1", "Show %1 more").arg(root.pinnedCount - 3)
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        color: Theme.surfaceVariantText
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: ZaloClient.pinnedSectionExpanded = true
                    }
                }
            }
        }

        Text {
            visible: root.searching && ZaloClient.peopleSearch.count > 0
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.topMargin: 8
            Layout.bottomMargin: 4
            text: I18n.t("Liên hệ & nhóm (%1)", "Contacts & groups (%1)").arg(ZaloClient.peopleSearch.count)
            font.family: Theme.fontFamily
            font.pixelSize: 13
            font.weight: Font.Medium
            color: Theme.surfaceText
        }
        ListView {
            id: peopleHitList
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            visible: root.searching && ZaloClient.peopleSearch.count > 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.maximumHeight: ZaloClient.messageSearch.count > 0 ? Math.min(peopleHitList.contentHeight, 56 * 4)
                                                                     : Number.POSITIVE_INFINITY
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: ZaloClient.peopleSearch
            delegate: Rectangle {
                id: personRow
                required property string convId
                required property string convName
                required property string avatar
                required property bool isGroup
                required property string text
                width: ListView.view.width
                height: 56
                color: personHover.hovered ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                HoverHandler { id: personHover }
                TapHandler {
                    onTapped: {
                        ZaloClient.openSearchResult(personRow.convId, personRow.convName, personRow.avatar, personRow.isGroup);
                        searchInput.text = "";
                    }
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: (point) => root.openConvMenuFor(personRow.convId, false,
                                                              personRow.mapToItem(root, point.position.x, point.position.y))
                }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 12
                    spacing: 8
                    ZAvatar {
                        size: 36
                        avatarUrl: personRow.avatar
                        name: personRow.convName
                        isGroup: personRow.isGroup
                        memberAvatars: personRow.isGroup ? ZaloClient.groupComposite(personRow.convId) : []
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: personRow.convName
                            elide: Text.ElideRight
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Medium
                            color: Theme.surfaceText
                        }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: personRow.text
                            elide: Text.ElideRight
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            color: Theme.surfaceVariantText
                        }
                    }
                }
            }
        }
        Text {
            visible: ZaloClient.messageSearch.count > 0
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.topMargin: 8
            Layout.bottomMargin: 4
            text: I18n.t("Tin nhắn (%1)", "Messages (%1)").arg(ZaloClient.messageSearch.count)
            font.family: Theme.fontFamily
            font.pixelSize: 13
            font.weight: Font.Medium
            color: Theme.surfaceText
        }
        ListView {
            id: messageHitList
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            visible: ZaloClient.messageSearch.count > 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: ZaloClient.messageSearch
            delegate: Rectangle {
                id: hitRow
                required property string msgId
                required property string convId
                required property string convName
                required property string avatar
                required property bool isGroup
                required property string senderName
                required property string text
                required property real ts
                width: ListView.view.width
                height: 60
                color: hitHover.hovered ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                HoverHandler { id: hitHover }
                TapHandler { onTapped: ZaloClient.openMessageFromSearch(hitRow.convId, hitRow.msgId) }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: (point) => root.openHitMenu({ msgId: hitRow.msgId, convId: hitRow.convId, text: hitRow.text },
                                                          hitRow.mapToItem(root, point.position.x, point.position.y))
                }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 12
                    spacing: 8
                    ZAvatar {
                        size: 36
                        avatarUrl: hitRow.avatar
                        name: hitRow.convName
                        isGroup: hitRow.isGroup
                        memberAvatars: hitRow.isGroup ? ZaloClient.groupComposite(hitRow.convId) : []
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: hitRow.convName
                                elide: Text.ElideRight
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                color: Theme.surfaceText
                            }
                            Text {
                                textFormat: Text.PlainText
                                text: hitRow.ts >= 946684800000 ? Qt.formatDate(new Date(hitRow.ts), "dd/MM/yy") : ""
                                font.family: Theme.fontFamily
                                font.pixelSize: 11
                                color: Theme.surfaceVariantText
                            }
                        }
                        Text {
                            Layout.fillWidth: true
                            text: (hitRow.senderName.length > 0 ? hitRow.senderName + ": " : "") + hitRow.text
                            textFormat: Text.PlainText
                            maximumLineCount: 1
                            elide: Text.ElideRight
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            color: Theme.surfaceVariantText
                        }
                    }
                }
            }
        }

        Text {
            visible: ZaloClient.fileSearch.count > 0
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.topMargin: 8
            Layout.bottomMargin: 4
            text: I18n.t("Tệp (%1)", "Files (%1)").arg(ZaloClient.fileSearch.count)
            font.family: Theme.fontFamily
            font.pixelSize: 13
            font.weight: Font.Medium
            color: Theme.surfaceText
        }
        ListView {
            id: fileHitList
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            visible: ZaloClient.fileSearch.count > 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.maximumHeight: Math.min(contentHeight, 56 * 3)
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: ZaloClient.fileSearch
            delegate: Rectangle {
                id: fileRow
                required property string msgId
                required property string convId
                required property string convName
                required property bool isGroup
                required property string senderName
                required property string text
                required property real ts
                width: ListView.view.width
                height: 56
                color: fileHover.hovered ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                HoverHandler { id: fileHover }
                TapHandler {
                    onTapped: {
                        ZaloClient.openMessageFromSearch(fileRow.convId, fileRow.msgId);
                        searchInput.text = "";
                    }
                }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 12
                    spacing: 8
                    Rectangle {
                        Layout.preferredWidth: 36
                        Layout.preferredHeight: 36
                        radius: Theme.shapeSmall
                        color: Theme.raised
                        ZIcon { anchors.centerIn: parent; name: "file"; size: 18; color: Theme.surfaceVariantText }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            text: fileRow.text
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            maximumLineCount: 1
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Medium
                            color: Theme.surfaceText
                        }
                        Text {
                            Layout.fillWidth: true
                            text: (fileRow.senderName.length > 0 ? fileRow.senderName + " · " : "") + fileRow.convName
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            maximumLineCount: 1
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            color: Theme.surfaceVariantText
                        }
                    }
                }
            }
        }

        Text {
            visible: root.matchedCommands.length > 0
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.topMargin: 8
            Layout.bottomMargin: 4
            text: I18n.t("Lệnh (%1)", "Commands (%1)").arg(root.matchedCommands.length)
            font.family: Theme.fontFamily
            font.pixelSize: 13
            font.weight: Font.Medium
            color: Theme.surfaceText
        }
        ColumnLayout {
            visible: root.matchedCommands.length > 0
            Layout.fillWidth: true
            spacing: 2
            Repeater {
                model: root.matchedCommands
                delegate: Rectangle {
                    id: cmdRow
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.leftMargin: 8
                    Layout.rightMargin: 8
                    implicitHeight: 40
                    radius: Theme.shapeMedium
                    color: cmdHover.hovered ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                    HoverHandler { id: cmdHover }
                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.runCommand(cmdRow.modelData.id)
                    }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        spacing: 10
                        ZIcon { name: cmdRow.modelData.icon; size: 18; color: Theme.surfaceVariantText }
                        Text {
                            Layout.fillWidth: true
                            text: I18n.t(cmdRow.modelData.vi, cmdRow.modelData.en)
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            color: Theme.surfaceText
                        }
                    }
                }
            }
        }

        Item {
            visible: convList.count === 0 && ZaloClient.messageSearch.count === 0 && ZaloClient.fileSearch.count === 0
                     && root.matchedCommands.length === 0
                     && !(root.searching && (ZaloClient.peopleSearch.count > 0 || ZaloClient.hiddenSearch.count > 0))
            Layout.fillWidth: true
            Layout.fillHeight: true

            ZEmptyState {
                objectName: "conversationsEmptyState"
                anchors.centerIn: parent
                width: Math.min(parent.width - 32, 260)
                busy: ZaloClient.isSyncing
                iconName: ZaloClient.conversationModel.searchQuery.length > 0 ? "search" : "chat"
                title: ZaloClient.conversationModel.searchQuery.length > 0 ? I18n.t("Không tìm thấy kết quả phù hợp", "No matching results")
                       : ZaloClient.conversationModel.viewMode === "archived" ? I18n.t("Không có hội thoại trong mục khác", "No conversations in other")
                       : ZaloClient.conversationModel.viewMode === "direct" ? I18n.t("Không có tin nhắn trực tiếp", "No direct messages")
                       : ZaloClient.conversationModel.activeCategory === "unread" ? I18n.t("Không có tin nhắn chưa đọc", "No unread messages")
                       : I18n.tr("no_conversations")
                subtitle: ZaloClient.isSyncing ? I18n.t("Đang tải danh sách trò chuyện...", "Loading your conversations...")
                          : (ZaloClient.conversationModel.searchQuery.length > 0
                             ? (root.lookupEligible
                                ? ""
                                : I18n.t("Nhập số điện thoại hoặc @username để tìm người mới trên Zalo.",
                                         "Enter a phone number or @username to find new people on Zalo."))
                             : I18n.t("Bấm biểu tượng thêm bạn ở trên để bắt đầu trò chuyện", "Use the add-friend button above to start chatting"))
                actionText: (root.searching && !root.lookupEligible && ZaloClient.isLoggedIn)
                            ? I18n.t("Tìm & thêm bạn", "Find & add people") : ""
                onActionTriggered: ZaloClient.openAddFriend()
            }
        }
    }

    ZPopup {
        id: labelSubMenu
        objectName: "labelSubMenu"
        width: 220
        height: Math.min(labelSubCol.implicitHeight + 16, Math.max(120, root.height - 24))
        padding: 8
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        onHeightChanged: if (visible) root.placeLabelSubMenu()
        background: Rectangle {
            color: Theme.surface
            radius: Theme.shapeMedium
            border.color: Theme.outlineVariant
        }
        contentItem: Flickable {
            clip: true
            contentWidth: width
            contentHeight: labelSubCol.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            HoverHandler {
                id: labelSubHover
                onHoveredChanged: if (!hovered) labelSubLeaveTimer.restart()
            }
            ColumnLayout {
                id: labelSubCol
                width: parent.width
                spacing: 2
                Repeater {
                    model: (labelSubMenu.visible && ZaloClient.labels.loaded) ? ZaloClient.labels.labels : []
                    LabelMenuRow {
                        id: labelSubRow
                        required property string color
                        required property string text
                        required property int id
                        dotColor: labelSubRow.color || ""
                        labelText: labelSubRow.text || ""
                        checked: root.menuConv.labelId === labelSubRow.id
                        onTriggered: { ZaloClient.labels.assign(root.menuConv.id, labelSubRow.id); labelSubMenu.close(); convMenu.close(); }
                    }
                }
                Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; Layout.topMargin: 3; Layout.bottomMargin: 3; color: Theme.outlineVariant }
                ZMenuRow {
                    icon: "edit"
                    label: I18n.t("Quản lý thẻ phân loại", "Manage labels")
                    onTriggered: { labelSubMenu.close(); convMenu.close(); ZaloClient.labels.manageOpen = true; }
                }
            }
        }
    }

    property var menuHit: ({})
    function openHitMenu(hit: var, p: point): void {
        root.menuHit = hit;
        const h = Math.max(hitMenu.height, hitMenu.implicitHeight);
        hitMenu.x = Math.max(8, Math.min(p.x, root.width - hitMenu.width - 8));
        hitMenu.y = Math.max(8, p.y + h > root.height - 8 ? p.y - h : p.y);
        hitMenu.originPoint = p;
        hitMenu.open();
    }

    ZPopup {
        id: hitMenu
        margins: 8
        width: 220
        height: hitMenuCol.implicitHeight + 12
        padding: 6
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle {
            color: Theme.surface
            radius: Theme.shapeMedium
            border.color: Theme.outlineVariant
        }
        contentItem: ColumnLayout {
            id: hitMenuCol
            spacing: 2
            ZMenuRow {
                icon: "open_external"
                label: I18n.t("Mở tin nhắn", "Open message")
                onTriggered: { hitMenu.close(); ZaloClient.openMessageFromSearch(root.menuHit.convId, root.menuHit.msgId); }
            }
            ZMenuRow {
                visible: root.menuHit.convId === ZaloClient.currentConversationId
                icon: "reply"
                label: I18n.t("Trả lời", "Reply")
                onTriggered: { hitMenu.close(); ZaloClient.setReplyTarget(root.menuHit.msgId); }
            }
            ZMenuRow {
                visible: root.menuHit.convId === ZaloClient.currentConversationId
                icon: "forward"
                label: I18n.t("Chuyển tiếp", "Forward")
                onTriggered: { hitMenu.close(); ZaloClient.openForwardModal(root.menuHit.msgId, root.menuHit.text); }
            }
            ZMenuRow {
                visible: (root.menuHit.text || "").length > 0
                icon: "copy"
                label: I18n.t("Sao chép", "Copy")
                onTriggered: { hitMenu.close(); ZaloClient.copyText(root.menuHit.text); }
            }
        }
    }

    ZPopup {
        id: convMenu
        margins: 8
        width: 240
        height: Math.min(convMenuCol.implicitHeight + 12, Math.max(140, root.height - 24))
        padding: 8
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        onClosed: labelSubMenu.close()
        background: Rectangle {
            color: Theme.surface
            radius: Theme.shapeMedium
            border.color: Theme.outlineVariant
        }

        contentItem: Flickable {
            clip: true
            contentWidth: width
            contentHeight: convMenuCol.implicitHeight
            boundsBehavior: Flickable.StopAtBounds

            ColumnLayout {
                id: convMenuCol
                width: parent.width
                spacing: 2
            ZMenuRow {
                icon: "pin"
                label: root.menuConv.isPinned ? I18n.t("Bỏ ghim hội thoại", "Unpin conversation")
                                              : I18n.t("Ghim hội thoại", "Pin conversation")
                onTriggered: { ZaloClient.pinConversation(root.menuConv.id); convMenu.close(); }
            }
            ZMenuRow {
                readonly property bool marked: root.menuConv.marked === true
                visible: marked || !root.menuConv.unread
                icon: "mark_unread"
                label: marked ? I18n.t("Bỏ đánh dấu chưa đọc", "Remove unread mark")
                              : I18n.t("Đánh dấu chưa đọc", "Mark as unread")
                onTriggered: { ZaloClient.toggleUnreadMark(root.menuConv.id); convMenu.close(); }
            }
            ZMenuRow {
                visible: root.menuConv.isMuted === true
                icon: "bell"
                label: I18n.t("Bật thông báo", "Unmute")
                onTriggered: { ZaloClient.muteConversationFor(root.menuConv.id, 0); convMenu.close(); }
            }
            Repeater {
                model: convMenu.visible ? [ { vi: "Tắt thông báo 1 giờ", en: "Mute for 1 hour", s: 3600 },
                         { vi: "Tắt thông báo 4 giờ", en: "Mute for 4 hours", s: 14400 },
                         { vi: "Tắt đến 8 giờ sáng", en: "Mute until 8 AM", s: -2 },
                         { vi: "Tắt cho đến khi mở lại", en: "Mute until I turn it back on", s: -1 } ] : []
                ZMenuRow {
                    required property string vi
                    required property string en
                    required property int s
                    visible: root.menuConv.isMuted !== true
                    icon: "bell_off"
                    label: I18n.t(vi, en)
                    onTriggered: { ZaloClient.muteConversationFor(root.menuConv.id, s); convMenu.close(); }
                }
            }
            Rectangle {
                visible: ZaloClient.labels.loaded
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                Layout.topMargin: 3
                Layout.bottomMargin: 3
                color: Theme.outlineVariant
            }
            ZMenuRow {
                id: labelParentRow
                visible: ZaloClient.labels.loaded
                icon: "label"
                label: I18n.t("Phân loại", "Label")
                hasSubmenu: true
                onTriggered: root.openLabelSubMenu()
                HoverHandler {
                    id: labelParentHover
                    onHoveredChanged: {
                        if (hovered) root.openLabelSubMenu();
                        else labelSubLeaveTimer.restart();
                    }
                }
            }
            Rectangle {
                visible: ZaloClient.splitPriorityInbox
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                Layout.topMargin: 3
                Layout.bottomMargin: 3
                color: Theme.outlineVariant
            }
            ZMenuRow {
                visible: ZaloClient.splitPriorityInbox
                readonly property bool archived: (root.menuRevision >= 0 && ZaloClient.isConversationArchived(root.menuConv.id))
                icon: "archive"
                label: archived ? I18n.t("Đưa về hội thoại chính", "Move back to main chats")
                                : I18n.t("Chuyển vào Hội thoại khác", "Move to Other conversations")
                onTriggered: { ZaloClient.archiveConversation(root.menuConv.id, !archived); convMenu.close(); }
            }
            ZMenuRow {
                readonly property bool hidden: (root.menuRevision >= 0 && ZaloClient.isConversationHidden(root.menuConv.id))
                visible: hidden || (root.menuRevision >= 0 && ZaloClient.canHideConversation(root.menuConv.id))
                icon: "eye_off"
                label: hidden ? I18n.t("Bỏ ẩn trò chuyện", "Unhide conversation")
                              : I18n.t("Ẩn trò chuyện", "Hide conversation")
                onTriggered: {
                    const id = root.menuConv.id;
                    const bypass = !!root.menuConv.revealed || id === ZaloClient.currentConversationId;
                    convMenu.close();
                    ZaloClient.requestHiddenFlow(hidden ? "unhide" : "hide", id, bypass);
                }
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                Layout.topMargin: 3
                Layout.bottomMargin: 3
                color: Theme.outlineVariant
            }
            ZMenuRow {
                icon: "trash"
                danger: true
                label: I18n.t("Xoá hội thoại", "Delete conversation")
                onTriggered: { convMenu.close(); deleteConfirm.open(); }
            }
            }
        }
    }

    ZConfirmDialog {
        id: deleteConfirm
        maxWidth: 340
        danger: true
        title: I18n.t("Xoá hội thoại", "Delete conversation")
        okText: I18n.t("Xoá", "Delete")
        Text {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: I18n.t("Toàn bộ tin nhắn của hội thoại này sẽ bị xoá ở phía bạn trên mọi thiết bị. Người kia vẫn giữ tin nhắn.",
                         "All messages of this conversation will be deleted for you on every device. The other side keeps them.")
            font.family: Theme.fontFamily
            font.pixelSize: 13
            color: Theme.surfaceText
        }
        onAccepted: ZaloClient.deleteConversationWithUndo(root.menuConv.id)
    }

    ZConfirmDialog {
        id: markAllReadDialog
        objectName: "markAllReadDialog"
        title: I18n.t("Đánh dấu tất cả đã đọc?", "Mark all as read?")
        okText: I18n.t("Đánh dấu", "Mark")
        Text {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: I18n.t("Mọi tin nhắn trong danh sách đang hiển thị sẽ được đánh dấu là đã đọc.",
                         "All messages in the conversations shown will be marked as read.")
            font.family: Theme.fontFamily
            font.pixelSize: 13
            color: Theme.surfaceText
        }
        onAccepted: ZaloClient.markAllConversationsRead()
    }
}
