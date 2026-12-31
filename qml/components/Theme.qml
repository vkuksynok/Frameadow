pragma Singleton

import QtQuick
import Frameadow

QtObject {
    readonly property bool dark: App.dark
    readonly property color accent: App.accent

    readonly property color page: dark ? "#1f1f1f" : "#ffffff"
    readonly property color canvas: dark ? "#141414" : "#ececec"
    readonly property color pane: dark ? "#2b2b2b" : "#f2f2f2"
    readonly property color flyout: dark ? "#2b2b2b" : "#f2f2f2"
    readonly property color border: dark ? "#4a4a4a" : "#cccccc"
    readonly property color separator: dark ? "#3d3d3d" : "#d9d9d9"
    readonly property color barTint: dark ? "#c81f1f1f" : "#c8f7f7f7"
    readonly property color placeholder: dark ? "#2d2d2d" : "#e6e6e6"

    readonly property color text: dark ? "#ffffff" : "#000000"
    readonly property color textSecondary: dark ? "#a6a6a6" : "#5f5f5f"
    readonly property color hover: dark ? "#1fffffff" : "#17000000"
    readonly property color pressed: dark ? "#38ffffff" : "#2e000000"

    readonly property string font: App.language === "ja" ? "Yu Gothic UI" : "Segoe UI"
    readonly property string icons: "Segoe MDL2 Assets"

    readonly property int titleBarHeight: 32
    readonly property int barHeight: 48
    readonly property int fast: 120
    readonly property int normal: 200
}
