pragma Singleton
import QtQuick
import Sen

QtObject {
    property var window: null
    signal shortcutsRequested()
    signal dismissMenusRequested()
    readonly property bool showing: window ? (window.visible && window.visibility !== Window.Minimized) : true
}
