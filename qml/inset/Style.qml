pragma Singleton
import QtQuick
import Mindarchy 1.0

QtObject {
    readonly property string family: "DM Sans"
    readonly property int rowHeight: 36
    readonly property int radius: 8
    readonly property color shell: ShellTheme.colors["#172129"] || "#172129"
    readonly property color foreground: ShellTheme.colors["#e0e9ee"] || "#e0e9ee"
    readonly property color accent: ShellTheme.colors["#70d8c4"] || "#70d8c4"
    readonly property bool dark: shell.hslLightness < 0.5
    readonly property color ink: mix(foreground, dark ? "white" : "black", dark ? .48 : .38)
    readonly property color muted: mix(shell, ink, .76)
    readonly property color line: mix(shell, ink, .19)
    readonly property color surface: dark ? mix(shell, ink, .055) : mix(shell, "white", .9)
    readonly property color well: mix(shell, "black", dark ? .17 : .055)
    readonly property color hover: mix(surface, ink, .09)
    readonly property color pressed: mix(surface, ink, .16)
    readonly property color selected: mix(surface, accent, dark ? .20 : .15)
    readonly property color selectedInk: legible(mix(accent, ink, .48), selected)
    readonly property color accentInk: contrast(accent, "#111322") >= 4.5 ? "#111322"
        : contrast(accent, "white") >= 4.5 ? "white" : "black"
    readonly property color danger: legible(ShellTheme.colors["#f08b83"] || "#f08b83", surface)
    readonly property color focus: legible(accent, surface)

    function mix(base: color, tint: color, amount: real): color {
        return Qt.tint(base, Qt.alpha(tint, amount))
    }
    function channel(v: real): real {
        return v <= .04045 ? v / 12.92 : Math.pow((v + .055) / 1.055, 2.4)
    }
    function luminance(c: color): real {
        return .2126 * channel(c.r) + .7152 * channel(c.g) + .0722 * channel(c.b)
    }
    function contrast(a: color, b: color): real {
        const first = luminance(a) + .05, second = luminance(b) + .05
        return Math.max(first / second, second / first)
    }
    function legible(fg: color, bg: color): color {
        for (let i = 0; i < 10 && contrast(fg, bg) < 4.5; ++i)
            fg = mix(fg, dark ? "white" : "black", .18)
        return fg
    }
}
