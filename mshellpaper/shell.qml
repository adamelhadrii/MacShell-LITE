//@ pragma UseQApplication
import QtQuick
import Quickshell
import "wall"

// MshellPaper on its own, for shells other than MacShell. Started by ~/.local/bin/mshellpaper.
ShellRoot {
    FontLoader { source: Qt.resolvedUrl("fonts/OpenRunde-Regular.otf") }
    FontLoader { source: Qt.resolvedUrl("fonts/OpenRunde-Semibold.otf") }
    Host {}
}
