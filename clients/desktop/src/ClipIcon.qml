import QtQuick
import QtQuick.Shapes

// A paperclip, drawn as a line in one colour (the glyph fonts here only have it in colour).
// Path from Feather Icons (MIT).
Item {
    id: icon
    property int size: 16
    property color tint: Ui.muted
    width: size
    height: size
    Shape {
        width: 24
        height: 24
        scale: icon.size / 24
        transformOrigin: Item.TopLeft
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: icon.tint
            strokeWidth: 2
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: "M21.44 11.05l-9.19 9.19a6 6 0 0 1-8.49-8.49l9.19-9.19a4 4 0 0 1 5.66 5.66l-9.2 9.19a2 2 0 0 1-2.83-2.83l8.49-8.48" }
        }
    }
}
