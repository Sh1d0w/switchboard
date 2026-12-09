import QtQuick

// Switchboard's icon, the one the launcher shows (pkgbuild/switchboard.svg, bundled as
// qrc:/switchboard.svg): the app's mark wherever a screen shows the brand. It keeps its own
// colours rather than the theme's, so it is the same icon on every theme, on the phone and in
// the READMEs.
//   AppIcon { size: 44 }
Image {
    property int size: 44
    width: size
    height: size
    source: "qrc:/switchboard.svg"
    // in logical pixels: Image renders the SVG at the screen's device pixel ratio itself
    sourceSize.width: size
    sourceSize.height: size
    fillMode: Image.PreserveAspectFit
    smooth: true
}
