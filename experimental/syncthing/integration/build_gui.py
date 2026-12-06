"""Build the small DISC override for the embedded Syncthing 2.1.7 GUI."""
from hashlib import sha256
from pathlib import Path
from urllib.request import Request, urlopen
import shutil

HERE = Path(__file__).resolve().parent
BUILD = HERE / "build"
UPSTREAM = BUILD / "upstream-gui-2.1.7"
BASE = "https://raw.githubusercontent.com/syncthing/syncthing/v2.1.7/gui/default/"
ASSETS = {
    "index.html": (
        "205ba7ee205561fbc376ad383733eef198fc1f14eb41b77a9e6b356c882894f5",
        '<script type="text/javascript" src="syncthing/core/syncthingController.js"></script>',
        '\n  <script type="text/javascript" src="assets/js/disc-folder-picker.js"></script>',
    ),
    "syncthing/folder/editFolderModalView.html": (
        "6b95849a746e26f674a4eb89472b80b3c43a1e815f9e2cd702ac3f1012996fda",
        '              <option ng-repeat="directory in directoryList" value="{{ directory }}" />\n            </datalist>',
        '\n            <disc-tf-picker ng-if="!editingFolderExisting()" folder-path-model="folderEditor.folderPath"></disc-tf-picker>',
    ),
}


def stock(path, digest):
    cache = UPSTREAM / Path(path).name
    if cache.exists():
        data = cache.read_bytes()
    else:
        request = Request(BASE + path, headers={"User-Agent": "DISC Syncthing UI build"})
        with urlopen(request, timeout=15) as response:
            data = response.read()
    if sha256(data).hexdigest() != digest:
        raise ValueError(f"Unexpected upstream asset {path}")
    if not cache.exists():
        cache.parent.mkdir(parents=True, exist_ok=True)
        cache.write_bytes(data)
    return data.decode("utf-8")


def build():
    gui = BUILD / "gui" / "default"
    for path, (digest, anchor, addition) in ASSETS.items():
        original = stock(path, digest)
        if original.count(anchor) != 1:
            raise ValueError(f"Unexpected insertion point in {path}")
        target = gui / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(original.replace(anchor, anchor + addition), encoding="utf-8", newline="\n")
    picker = gui / "assets/js/disc-folder-picker.js"
    picker.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(HERE / "folder-picker.js", picker)


if __name__ == "__main__":
    build()
