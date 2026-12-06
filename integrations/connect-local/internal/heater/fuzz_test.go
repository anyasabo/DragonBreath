package heater_test

import (
	"os"
	"path/filepath"
	"testing"

	"github.com/anyasabo/dragonbreath-connect/internal/heater"
)

// The body comes from the LAN. ParseState must not panic, and a body that it takes has a
// known mode and action.
func FuzzParseState(f *testing.F) {
	names, _ := filepath.Glob(filepath.Join(fixtures, "*.json"))
	for _, name := range names {
		body, err := os.ReadFile(name)
		if err != nil {
			f.Fatal(err)
		}

		f.Add(body)
	}

	f.Fuzz(func(t *testing.T, body []byte) {
		got, err := heater.ParseState(body)
		if err != nil {
			return
		}

		if got.DeviceID == "" || got.Mode == "" || got.Action == "" {
			t.Errorf("ParseState took a body with no device_id, mode or action: %+v", got)
		}
	})
}
