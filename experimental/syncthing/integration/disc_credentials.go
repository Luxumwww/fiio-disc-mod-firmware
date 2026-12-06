package config

import (
	"io"
	"os"
	"path/filepath"
	"strings"
	"sync"
)

var discCredentialLock sync.Mutex

// RecordDISCCredentials binds a known plaintext password to the active hash.
// The path is set only by DISC's local worker, in its root-only profile.
func (c GUIConfiguration) RecordDISCCredentials(password string) {
	discCredentialLock.Lock()
	defer discCredentialLock.Unlock()
	c.writeDISCCredentials(password)
}

func (c GUIConfiguration) RefreshDISCUsername() {
	discCredentialLock.Lock()
	defer discCredentialLock.Unlock()
	path := os.Getenv("DISC_SYNCTHING_CREDENTIAL_FILE")
	if path == "" {
		return
	}
	data, err := os.ReadFile(path)
	if err != nil {
		return
	}
	fields := strings.SplitN(string(data), "\n", 4)
	if len(fields) == 4 && fields[0] == c.Password && fields[1] != c.User {
		c.writeDISCCredentials(fields[2])
	}
}

func (c GUIConfiguration) writeDISCCredentials(password string) {
	path := os.Getenv("DISC_SYNCTHING_CREDENTIAL_FILE")
	if path == "" || c.AuthMode == AuthModeLDAP || c.User == "" ||
		c.Password == "" || password == "" || strings.ContainsAny(c.User+password, "\r\n\x00") {
		return
	}
	next := c.Password + "\n" + c.User + "\n" + password + "\n"
	if previous, err := os.ReadFile(path); err == nil && string(previous) == next {
		return
	}
	file, err := os.CreateTemp(filepath.Dir(path), ".gui-credentials-")
	if err != nil {
		return
	}
	defer os.Remove(file.Name())
	_, writeErr := io.WriteString(file, next)
	if closeErr := file.Close(); writeErr == nil && closeErr == nil {
		_ = os.Rename(file.Name(), path)
	}
}
