pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Window
import Sen

Item {
    id: root
    width: size
    height: size
    implicitWidth: size
    implicitHeight: size

    readonly property bool windowShowing: Window.window ? (Window.window.visible && Window.window.visibility !== Window.Minimized) : true

    property string avatarUrl: ""
    property string name: ""
    property int size: 40
    property bool isOnline: false
    property bool isInactive: false
    property string presencePlatform: ""
    property int memberCount: 0
    property bool isGroup: memberCount > 0
    property bool isVerified: false
    property bool showStatusDot: false
    property var memberAvatars: []
    property bool retrying: false
    property bool reloading: false
    property int retryAttempt: 0
    readonly property int retryRevision: ZaloClient.imageRetryRevision

    readonly property bool hasImage: avatarImage.status === Image.Ready
    readonly property bool imagePending: root.avatarUrl.length > 0
                                        && (root.retrying || avatarImage.status === Image.Loading || avatarImage.status === Image.Null)
    readonly property bool isMyDocs: !root.isGroup && root.name === "My Documents"
    readonly property bool showVerifiedBadge: (root.isVerified || root.isMyDocs) && !root.isGroup
    readonly property color placeholderColor: Theme.surfaceLow
    readonly property bool composite: root.isGroup && root.avatarUrl.length === 0 && root.memberAvatars.length > 0
    readonly property int shownMembers: root.memberCount > 4 ? 3 : Math.min(4, root.memberAvatars.length)
    readonly property bool countCell: root.memberCount > 4
    readonly property color bgColor: root.imagePending ? root.placeholderColor
                                                       : (root.isMyDocs ? Theme.zaloBlue : root.paletteColor(root.name || ""))
    // Material 3 Expressive silhouettes, stable per name so a person keeps the
    // same avatar shape everywhere.  Disabled by the "Material shapes" toggle.
    readonly property string shapeVariant: root.materialShape()

    function reload(): void {
        retryTimer.stop();
        root.reloading = true;
        root.reloading = false;
    }

    function scheduleRetry(): void {
        root.retrying = true;
        if (retryTimer.running || root.retryAttempt >= 5) return;
        retryTimer.interval = root.retryAttempt === 0 ? 2000
                              : (root.retryAttempt === 1 ? 5000
                                 : (root.retryAttempt === 2 ? 15000 : 30000));
        retryTimer.start();
    }

    onAvatarUrlChanged: {
        retryTimer.stop();
        root.retrying = false;
        root.retryAttempt = 0;
    }

    onRetryRevisionChanged: {
        root.retryAttempt = 0;
        if (root.retrying || avatarImage.status === Image.Error) root.reload();
    }

    Timer {
        id: retryTimer
        onTriggered: {
            if (!root.retrying || (!root.composite && avatarImage.status !== Image.Error)) return;
            root.retryAttempt = root.retryAttempt + 1;
            root.reload();
        }
    }

    function materialShape(): string {
        if (!Theme.materialShapes) return "circle";
        const key = root.name || "";
        var h = 0;
        for (var i = 0; i < key.length; i++) h = (h * 31 + key.charCodeAt(i)) % 9973;
        if (h < 0) h = -h;
        const bucket = h % 100;
        if (bucket < 50) return "squircle";
        if (bucket < 78) return "circle";
        if (bucket < 90) return "cookie";
        if (bucket < 97) return "clover";
        return "flower";
    }

    function shapeSource(variant: string, side: real, color: color): url {
        return "image://shape/" + variant + "/" + Math.max(8, Math.ceil(side))
                + "/" + encodeURIComponent(String(color));
    }

    // image:// ids embed the remote URL.  Zalo avatar URLs already carry a
    // signed `key`/`time` query, so the shape tag must be appended with '&'
    // instead of a second '?' (which corrupts the signature -> HTTP 403).
    function avatarSource(url: string): string {
        if (!url || url.length === 0) return "";
        const separator = url.indexOf("?") >= 0 ? "&" : "?";
        return "image://avatar/" + encodeURIComponent(url) + separator + "shape=" + root.shapeVariant;
    }

    function paletteColor(key: string): color {
        var palette = ["#0284C7", "#059669", "#EA580C", "#DC2626", "#7C3AED", "#2563EB", "#0D9488"];
        var hash = 0;
        for (var i = 0; i < key.length; i++) hash = (hash * 31 + key.charCodeAt(i)) % palette.length;
        return key.length > 0 ? palette[Math.abs(hash)] : Theme.surfaceHighest;
    }

    function initials(text: string): string {
        var trimmed = (text || "").trim();
        if (trimmed.length === 0) return "";
        var parts = trimmed.split(/\s+/).filter(function(p) { return p.length > 0; });
        if (parts.length === 0) return "";
        if (parts.length === 1) return parts[0].charAt(0).toUpperCase();
        return (parts[0].charAt(0) + parts[parts.length - 1].charAt(0)).toUpperCase();
    }

    Image {
        anchors.fill: parent
        visible: !root.hasImage && !root.composite
        source: root.shapeSource(root.shapeVariant, root.size, root.bgColor)
        sourceSize.width: Math.max(8, Math.ceil(root.size))
        sourceSize.height: Math.max(8, Math.ceil(root.size))
        fillMode: Image.PreserveAspectFit
        cache: true
        asynchronous: false
    }

    Item {
        anchors.fill: parent
        visible: !root.hasImage && !root.composite

        Text {
            anchors.centerIn: parent
            visible: !root.imagePending && !root.isGroup && !root.isMyDocs && text.length > 0
            textFormat: Text.PlainText
            text: root.initials(root.name)
            font.family: Theme.fontFamily
            font.weight: Font.Medium
            font.pixelSize: Math.max(9, Math.floor(root.size * (text.length > 1 ? 0.36 : 0.42)))
            color: "#FFFFFF"
        }

        ZIcon {
            anchors.centerIn: parent
            visible: !root.imagePending && (root.isGroup || root.isMyDocs || root.initials(root.name).length === 0)
            name: root.isMyDocs ? "my_docs" : (root.isGroup ? "contacts" : "user")
            size: Math.max(12, Math.floor(root.size * 0.5))
            color: "#FFFFFF"
        }
    }

    Image {
        id: avatarImage
        anchors.fill: parent
        asynchronous: true
        cache: true
        smooth: true
        fillMode: Image.PreserveAspectFit
        sourceSize.width: Math.max(1, Math.ceil(root.size))
        sourceSize.height: Math.max(1, Math.ceil(root.size))
        source: root.reloading ? ""
                : (root.avatarUrl.length > 0 ? root.avatarSource(root.avatarUrl) : "")
        visible: root.hasImage
        opacity: root.hasImage ? 1.0 : 0.0
        Behavior on opacity { NumberAnimation { duration: 150 } }
        onStatusChanged: {
            if (avatarImage.status === Image.Ready) {
                retryTimer.stop();
                root.retrying = false;
                root.retryAttempt = 0;
            } else if (avatarImage.status === Image.Error && root.avatarUrl.length > 0) {
                const transientFailure = ZaloClient.isImageFailureTransient(root.avatarUrl);
                root.retrying = transientFailure || root.composite;
                if (transientFailure) root.scheduleRetry();
            }
        }
    }

    function presenceIcon(platform: string): url {
        if (platform === "pc" || platform === "mobile" || platform === "web")
            return "qrc:/Sen/assets/icons/presence-" + platform + (Theme.dark ? "-dark.svg" : "-light.svg");
        return "";
    }

    Rectangle {
        visible: root.showStatusDot && (root.isOnline || root.isInactive)
                 && root.presenceIcon(root.presencePlatform).toString().length === 0
                 && !root.isGroup && !root.showVerifiedBadge
        width: Math.max(11, Math.round(root.size * 0.35))
        height: width
        radius: width / 2
        color: root.isOnline ? Theme.onlineGreen : Theme.surfaceVariantText
        border.color: Theme.surface
        border.width: root.size >= 40 ? 2 : 1.5
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.bottomMargin: -Math.round(width * 0.15)
        anchors.rightMargin: -Math.round(width * 0.15)
    }

    // Flat green platform icon beside the avatar (replaces the plain dot when
    // we know the device).  No badge background — just the vector glyph.
    Image {
        visible: root.showStatusDot && root.isOnline && root.presenceIcon(root.presencePlatform).toString().length > 0
                 && !root.isGroup && !root.showVerifiedBadge
        width: Math.max(15, Math.round(root.size * 0.40))
        height: width
        source: root.presenceIcon(root.presencePlatform)
        smooth: true
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.bottomMargin: -Math.round(width * 0.18)
        anchors.rightMargin: -Math.round(width * 0.18)
    }

    Rectangle {
        visible: root.showVerifiedBadge
        width: Math.max(14, Math.round(root.size * 0.36))
        height: width
        radius: width / 2
        color: Theme.surface
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.bottomMargin: -Math.round(width * 0.12)
        anchors.rightMargin: -Math.round(width * 0.12)

        ZIcon {
            anchors.centerIn: parent
            name: "verified_badge"
            size: Math.max(12, parent.width - 2)
            color: "#F59300"
        }

        ZIcon {
            anchors.centerIn: parent
            name: "verified_check"
            size: Math.max(10, Math.round((parent.width - 2) * 0.78))
            color: "#FFFFFF"
        }
    }

    Item {
        id: compositeBox
        anchors.fill: parent
        visible: root.composite
        readonly property int cells: root.shownMembers + (root.countCell ? 1 : 0)
        readonly property real cell: cells <= 2 ? root.size * 0.62 : root.size * 0.54
        function cellX(i: int): real {
            if (cells <= 2) return i === 0 ? 0 : root.size - cell;
            if (cells === 3) return i === 0 ? (root.size - cell) / 2 : (i === 1 ? 0 : root.size - cell);
            return i % 2 === 0 ? 0 : root.size - cell;
        }
        function cellY(i: int): real {
            if (cells <= 2) return i === 0 ? 0 : root.size - cell;
            if (cells === 3) return i === 0 ? 0 : root.size - cell;
            return i < 2 ? 0 : root.size - cell;
        }

        Repeater {
            model: root.composite ? root.memberAvatars.slice(0, root.shownMembers) : []
            delegate: Item {
                id: memberCell
                required property string name
                required property string avatar
                required property int index
                x: compositeBox.cellX(memberCell.index)
                y: compositeBox.cellY(memberCell.index)
                width: compositeBox.cell
                height: compositeBox.cell
                readonly property bool unnamed: (memberCell.name || "").length === 0
                property bool failed: false
                onAvatarChanged: failed = false
                readonly property bool pending: memberImage.status === Image.Loading && !memberCell.failed
                readonly property color cellColor: memberCell.pending ? root.placeholderColor
                                                     : memberCell.unnamed ? (ThemeManager.isDarkMode ? "#4A5361" : "#B8C1CC")
                                                                          : root.paletteColor(memberCell.name)
                Image {
                    anchors.fill: parent
                    visible: memberImage.status !== Image.Ready
                    source: root.shapeSource(root.shapeVariant, compositeBox.cell, memberCell.cellColor)
                    sourceSize.width: Math.max(8, Math.ceil(compositeBox.cell))
                    sourceSize.height: Math.max(8, Math.ceil(compositeBox.cell))
                    fillMode: Image.PreserveAspectFit
                    cache: true
                    asynchronous: false
                }
                ZIcon {
                    anchors.centerIn: parent
                    visible: memberCell.unnamed && memberImage.status !== Image.Ready && !memberCell.pending
                    name: "user"
                    size: Math.max(8, Math.floor(compositeBox.cell * 0.6))
                    color: "#FFFFFF"
                }
                Text {
                    anchors.centerIn: parent
                    visible: !memberCell.unnamed && memberImage.status !== Image.Ready && !memberCell.pending
                    textFormat: Text.PlainText
                    text: root.initials(memberCell.name).charAt(0)
                    font.family: Theme.fontFamily
                    font.weight: Font.Medium
                    font.pixelSize: Math.max(7, Math.floor(compositeBox.cell * 0.45))
                    color: "#FFFFFF"
                }
                Image {
                    id: memberImage
                    anchors.fill: parent
                    asynchronous: true
                    cache: true
                    smooth: true
                    sourceSize.width: Math.max(1, Math.ceil(compositeBox.cell))
                    sourceSize.height: Math.max(1, Math.ceil(compositeBox.cell))
                    source: (memberCell.avatar || "").length > 0 && !(memberCell.failed && root.reloading)
                            ? root.avatarSource(memberCell.avatar)
                            : ""
                    visible: status === Image.Ready
                    onStatusChanged: {
                        if (memberImage.status === Image.Ready) {
                            memberCell.failed = false;
                        } else if (memberImage.status === Image.Error) {
                            memberCell.failed = ZaloClient.isImageFailureTransient(memberCell.avatar);
                            if (memberCell.failed) root.scheduleRetry();
                        }
                    }
                }
            }
        }
        Item {
            visible: root.countCell
            x: compositeBox.cellX(3)
            y: compositeBox.cellY(3)
            width: compositeBox.cell
            height: compositeBox.cell
            Image {
                anchors.fill: parent
                source: root.shapeSource(root.shapeVariant, compositeBox.cell, Theme.surfaceLow)
                sourceSize.width: Math.max(8, Math.ceil(compositeBox.cell))
                sourceSize.height: Math.max(8, Math.ceil(compositeBox.cell))
                fillMode: Image.PreserveAspectFit
                cache: true
                asynchronous: false
            }
            Text {
                anchors.centerIn: parent
                textFormat: Text.PlainText
                text: root.memberCount > 99 ? "99+" : root.memberCount
                font.family: Theme.fontFamily
                font.pixelSize: Math.max(7, Math.floor(compositeBox.cell * (root.memberCount > 99 ? 0.32 : 0.42)))
                color: Theme.surfaceVariantText
            }
        }
    }
}
