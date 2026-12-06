import QtQuick
import QtQuick.Shapes

Item {
    id: root

    property string name
    property color color: "white"
    implicitWidth: 24
    implicitHeight: 24

    readonly property var strokes: ({
        search: "M16 16l4 4 M18 10.5a7.5 7.5 0 1 1-15 0 7.5 7.5 0 0 1 15 0",
        now: "M3 12a9 9 0 1 1 18 0 9 9 0 0 1-18 0 M10 12a2 2 0 1 1 4 0 2 2 0 0 1-4 0",
        home: "M3 11l9-8 9 8 M6 10v10h12V10 M10 20v-5h4v5",
        radio: "M12 12h.01 M8.5 8.5a5 5 0 0 0 0 7 M15.5 8.5a5 5 0 0 1 0 7 M5.5 5.5a9 9 0 0 0 0 13 M18.5 5.5a9 9 0 0 1 0 13",
        library: "M4 4v16 M9 4v16 M14 5l6 14",
        history: "M3 11a9 9 0 1 1 2.4 7.1 M3 5v6h6 M12 7v5l3 2",
        downloads: "M12 3v12 M7 10l5 5 5-5 M4 16v4h16v-4",
        queue: "M9 5h11 M9 12h11 M9 19h11 M4 5h.01 M4 12h.01 M4 19h.01",
        shuffle: "M3 6h2c4.5 0 5.5 12 11 12h4 M16 14l4 4-4 4 M3 18h2c4.5 0 5.5-12 11-12h4 M16 2l4 4-4 4",
        repeat: "M4 10V8a3 3 0 0 1 3-3h13l-3-3 M20 5l-3 3 M20 14v2a3 3 0 0 1-3 3H4l3 3 M4 19l3-3",
        repeatOne: "M4 10V8a3 3 0 0 1 3-3h13l-3-3 M20 5l-3 3 M20 14v2a3 3 0 0 1-3 3H4l3 3 M4 19l3-3 M10.5 10.5l2-1.5v6",
        volume: "M3 9h4l5-4v14l-5-4H3z M15 9a4 4 0 0 1 0 6 M18 6a8 8 0 0 1 0 12",
        mute: "M3 9h4l5-4v14l-5-4H3z M16 9l5 6 M21 9l-5 6",
        heart: "M12 20s-9-5-9-11a4.5 4.5 0 0 1 9-1 4.5 4.5 0 0 1 9 1c0 6-9 11-9 11Z",
        fullscreen: "M9 4H4v5 M15 4h5v5 M4 15v5h5 M20 15v5h-5",
        restore: "M4 9h5V4 M20 9h-5V4 M4 15h5v5 M20 15h-5v5",
        minimize: "M5 18h14",
        maximize: "M5 5h14v14H5z",
        close: "M6 6l12 12 M18 6L6 18",
        add: "M12 5v14 M5 12h14",
        back: "M14 5l-7 7 7 7",
        up: "M6 15l6-6 6 6",
        down: "M6 9l6 6 6-6",
        more: "M5 12h.01 M12 12h.01 M19 12h.01",
        refresh: "M20 11a8 8 0 1 0-2 6 M20 5v6h-6",
        note: "M9 18V5l11-2v13 M9 7l11-2 M9 18a3 2 0 1 1-6 0 3 2 0 0 1 6 0 M20 16a3 2 0 1 1-6 0 3 2 0 0 1 6 0"
    })
    readonly property var fills: ({
        play: "M8 4l13 8-13 8z",
        pause: "M6 5h4v14H6z M14 5h4v14h-4z",
        stop: "M6 6h12v12H6z",
        previous: "M5 5h2v14H5z M19 5L8 12l11 7z",
        next: "M17 5h2v14h-2z M5 5l11 7-11 7z",
        heartFilled: "M12 20s-9-5-9-11a4.5 4.5 0 0 1 9-1 4.5 4.5 0 0 1 9 1c0 6-9 11-9 11Z"
    })

    Shape {
        width: 24
        height: 24
        anchors.centerIn: parent
        scale: Math.min(root.width, root.height) / 24
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: root.name in root.strokes ? root.color : "transparent"
            strokeWidth: 1.8
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            fillColor: root.name in root.fills ? root.color : "transparent"
            PathSvg { path: root.strokes[root.name] || root.fills[root.name] || "" }
        }
    }
}
