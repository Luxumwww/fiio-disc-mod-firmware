"""Apply DISC's local UI integration to official Syncthing."""
from pathlib import Path
from shutil import copyfile
import sys

HERE = Path(__file__).resolve().parent
SOURCE = Path(sys.argv[1]) if len(sys.argv) > 1 else HERE / "build/cross/syncthing"


def modify(path, anchor, addition):
    path = SOURCE / path
    data = path.read_text(encoding="utf-8")
    if anchor + addition in data:
        return
    if data.count(anchor) != 1:
        raise ValueError(f"Upstream source changed in {path}")
    path.write_text(data.replace(anchor, anchor + addition), encoding="utf-8", newline="\n")


def apply():
    copyfile(HERE / "disc_credentials.go", SOURCE / "lib/config/disc_credentials.go")
    copyfile(HERE / "disc_status.go", SOURCE / "lib/syncthing/disc_status.go")
    modify("lib/syncthing/syncthing.go", "\ta.Internals = newInternals(m)\n",
           "\ta.addDISCStatus(m.ConnectedTo)\n")
    modify("lib/config/guiconfiguration.go", "\tc.Password = string(hash)\n",
           "\tc.RecordDISCCredentials(password)\n")
    modify("lib/api/api_auth.go", "\tif auth(req.Username, req.Password, m.guiCfg, m.ldapCfg) {\n",
           "\t\tm.guiCfg.RecordDISCCredentials(req.Password)\n")
    modify("lib/api/api.go", "func (s *service) CommitConfiguration(from, to config.Configuration) bool {\n",
           "\tto.GUI.RefreshDISCUsername()\n")


if __name__ == "__main__":
    apply()
