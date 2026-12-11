import QtQuick
import QtQuick.Dialogs

// Downloads a chat's picture or video: its original file (GET /api/v1/blobs/<sha>, not the scaled copy
// shown), under its own name made safe (Backend::pictureFileName), where the user picks. The
// dialog opens in the Downloads folder on a name nothing there has yet. What is saved is taken
// when the dialog opens: the viewer stepping on meanwhile changes nothing. When the dialog
// closes (saved or not) the keys go back to what had them: the viewer's Left/Right work again.
FileDialog {
    id: saver
    property var picture: ({}) // { sha, name, mime, file }: the one the dialog is for (file: its safe name)
    property Item returnFocus: null // what had the keys when the dialog opened
    // the outcome, for the window's toast: file is the saved file's path, "" when not saved
    signal notice(string message, string file)

    title: qsTr("Download “%1”").arg(picture.file || "") // (the safe name: an agent's own may be anything)
    fileMode: FileDialog.SaveFile

    // item: { sha, name, mime } (a picture not on the server yet, url only, has nothing to save);
    // from: the item the keys return to when the dialog closes. A sha is a blob's id (64 hex
    // digits), never a path of its own: it goes into the request's path.
    function save(item, from) {
        if (!item || !/^[0-9a-f]{64}$/.test(String(item.sha || "")))
            return
        const video = Ui.isVideo(item.mime || "")
        // (a video keeps its own extension when it is a video's, else .mp4; the name made safe as an artifact's)
        const own = (/\.(mp4|webm|mov|mkv)$/i.exec(String(item.name || "")) || [])[1]
        const name = video ? backend.artifactFileName(item.name || "video", (own || "mp4").toLowerCase(), 0)
                           : backend.pictureFileName(item.name || "", item.mime || "")
        picture = { sha: String(item.sha), name: item.name || "", mime: item.mime || "", file: name }
        const ext = name.slice(name.lastIndexOf(".") + 1)
        nameFilters = [(video ? qsTr("%1 video (*.%2)") : qsTr("%1 picture (*.%2)")).arg(ext.toUpperCase()).arg(ext), qsTr("All files (*)")]
        defaultSuffix = ext
        const file = backend.downloadPath(name)
        currentFolder = file.slice(0, file.lastIndexOf("/"))
        selectedFile = file
        returnFocus = from || null
        open()
    }
    onAccepted: { saveTo(selectedFile.toString()); Qt.callLater(saver.restoreFocus) }
    onRejected: Qt.callLater(saver.restoreFocus)
    function restoreFocus() {
        const to = returnFocus
        returnFocus = null
        if (to && to.visible)
            to.forceActiveFocus()
    }

    // the picture to file (a file:// URL), replacing what is there (the dialog asked)
    function saveTo(file) {
        const sha = picture.sha
        if (!sha)
            return
        backend.download("/blobs/" + sha, file, null, (err, path) => {
            if (err)
                saver.notice(qsTr("Not saved: %1").arg(err), "")
            else
                saver.notice(qsTr("Saved %1").arg(path.slice(path.lastIndexOf("/") + 1)), path)
        })
    }
}
