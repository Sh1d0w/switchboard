import QtQuick
import QtQuick.Dialogs

// Downloads a chat's picture: its original file (GET /api/v1/blobs/<sha>, not the scaled copy
// shown), under its own name made safe (Backend::pictureFileName), where the user picks. The
// dialog opens in the Downloads folder on a name nothing there has yet. What is saved is taken
// when the dialog opens: the viewer stepping on meanwhile changes nothing.
FileDialog {
    id: saver
    property var picture: ({}) // { sha, name, mime }: the one the dialog is for
    // the outcome, for the window's toast: file is the saved file's path, "" when not saved
    signal notice(string message, string file)

    title: qsTr("Download “%1”").arg(picture.name || "")
    fileMode: FileDialog.SaveFile

    // item: { sha, name, mime } (a picture not on the server yet, url only, has nothing to save)
    function save(item) {
        if (!item || !item.sha)
            return
        picture = { sha: item.sha, name: item.name || "", mime: item.mime || "" }
        const name = backend.pictureFileName(picture.name, picture.mime)
        const ext = name.slice(name.lastIndexOf(".") + 1)
        nameFilters = [qsTr("%1 picture (*.%2)").arg(ext.toUpperCase()).arg(ext), qsTr("All files (*)")]
        defaultSuffix = ext
        const file = backend.downloadPath(name)
        currentFolder = file.slice(0, file.lastIndexOf("/"))
        selectedFile = file
        open()
    }
    onAccepted: saveTo(selectedFile.toString())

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
