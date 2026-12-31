import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Universal
import Frameadow

// White text on the accent colour in both themes.
Button {
    highlighted: true
    Universal.foreground: enabled ? "#ffffff" : Theme.text
}
