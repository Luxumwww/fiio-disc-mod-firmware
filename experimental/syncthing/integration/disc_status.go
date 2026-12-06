package syncthing

import (
	"context"
	"fmt"
	"os"
	"time"

	"github.com/syncthing/syncthing/lib/config"
	"github.com/syncthing/syncthing/lib/events"
	"github.com/syncthing/syncthing/lib/protocol"
)

type discStatus struct {
	path, session string
	cfg           config.Wrapper
	myID          protocol.DeviceID
	connected     func(protocol.DeviceID) bool
	sub           events.Subscription
}

type discScan struct {
	rate float64
	at   time.Time
}

func (s *discStatus) Serve(ctx context.Context) error {
	defer s.sub.Unsubscribe()
	defer os.Remove(s.path)
	defer os.Remove(s.path + ".new")
	scans := make(map[string]discScan)
	ticker := time.NewTicker(3 * time.Second)
	defer ticker.Stop()
	in, out := protocol.TotalInOut()
	at := time.Now()
	var seq uint64
	for {
		select {
		case <-ctx.Done():
			return nil
		case e, ok := <-s.sub.C():
			if !ok {
				return nil
			}
			d, ok := e.Data.(map[string]any)
			if !ok {
				continue
			}
			folder, _ := d["folder"].(string)
			if folder == "" {
				continue
			}
			switch e.Type {
			case events.StateChanged:
				if d["to"] == "scanning" {
					scans[folder] = discScan{}
				} else {
					delete(scans, folder)
				}
			case events.FolderScanProgress:
				// A final progress event may arrive after "idle". Don't
				// use that event to restart reporting a finished scan.
				if _, scanning := scans[folder]; scanning {
					if rate, ok := d["rate"].(float64); ok {
						scans[folder] = discScan{rate, e.Time}
					}
				}
			}
		case <-ticker.C:
			now := time.Now()
			dur := now.Sub(at).Seconds()
			nextIn, nextOut := protocol.TotalInOut()
			recv, send := int64(float64(nextIn-in)/dur), int64(float64(nextOut-out)/dur)
			in, out, at = nextIn, nextOut, now
			peers, connected := 0, 0
			for id := range s.cfg.Devices() {
				if id == s.myID {
					continue
				}
				peers++
				if s.connected(id) {
					connected++
				}
			}
			rate := 0.0
			measured := false
			for _, scan := range scans {
				if !scan.at.IsZero() && now.Sub(scan.at) < 7*time.Second {
					rate += scan.rate
					measured = true
				}
			}
			bps := int64(rate)
			if len(scans) != 0 && !measured {
				bps = -1 // Directory walk has not produced a hash rate yet.
			}
			if connected == 0 {
				recv, send = 0, 0
			}
			seq++
			line := fmt.Appendf(nil, "%s %d %d %d %d %d %d %d\n",
				s.session, seq, peers, connected, len(scans), bps, recv, send)
			if os.WriteFile(s.path+".new", line, 0600) == nil {
				_ = os.Rename(s.path+".new", s.path)
			}
		}
	}
}

func (a *App) addDISCStatus(connected func(protocol.DeviceID) bool) {
	path, session := os.Getenv("DISC_SYNCTHING_STATUS_FILE"), os.Getenv("DISC_SYNCTHING_SESSION")
	if path == "" || session == "" {
		return
	}
	sub := a.evLogger.Subscribe(events.StateChanged | events.FolderScanProgress)
	a.mainService.Add(&discStatus{path, session, a.cfg, a.myID, connected, sub})
}
