package heater_test

import (
	"os"
	"path/filepath"
	"testing"

	"github.com/anyasabo/dragonbreath-connect/internal/heater"
)

// fixtures is the folder of the state documents of DragonBreath (roadmap B3). The C2 host
// test of the firmware writes them, and the schema checks of the firmware repository check
// them against api/openapi.yaml. This module reads the same copy.
const fixtures = "../../../../api/fixtures/state"

func readFixture(t *testing.T, name string) []byte {
	t.Helper()

	body, err := os.ReadFile(filepath.Join(fixtures, name+".json"))
	if err != nil {
		t.Fatalf("read the fixture %s: %v", name, err)
	}

	return body
}

func TestParseStateOfEachFixture(t *testing.T) {
	t.Parallel()

	tests := []struct {
		fixture  string
		mode     heater.Mode
		action   heater.Action
		chamberC float64
		targetC  float64
	}{
		{"off", heater.ModeOff, heater.ActionOff, 24.3, 0},
		{"auto_armed", heater.ModeAuto, heater.ActionWaiting, 24.3, 0},
		{"auto_heating", heater.ModeAuto, heater.ActionHeating, 41.5, 60},
		{"manual", heater.ModeHeat, heater.ActionHeating, 24.3, 50},
		{"dry", heater.ModeDry, heater.ActionDrying, 24.3, 55},
		{"fan_only", heater.ModeFanOnly, heater.ActionCoolingDown, 24.3, 0},
		{"fault", heater.ModeOff, heater.ActionFault, 24.3, 0},
	}
	for _, tc := range tests {
		t.Run(tc.fixture, func(t *testing.T) {
			t.Parallel()

			got, err := heater.ParseState(readFixture(t, tc.fixture))
			if err != nil {
				t.Fatalf("ParseState: %v", err)
			}

			if got.Mode != tc.mode || got.Action != tc.action {
				t.Errorf("mode and action: got %s and %s, want %s and %s", got.Mode, got.Action, tc.mode, tc.action)
			}

			if got.ChamberC == nil || *got.ChamberC != tc.chamberC {
				t.Errorf("chamber: got %v, want %v", got.ChamberC, tc.chamberC)
			}

			if got.TargetC == nil || *got.TargetC != tc.targetC {
				t.Errorf("target: got %v, want %v", got.TargetC, tc.targetC)
			}

			if got.DeviceID == "" || got.Firmware == "" {
				t.Errorf("device_id %q and firmware %q must not be empty", got.DeviceID, got.Firmware)
			}
		})
	}
}

func TestParseStateOfEveryFixture(t *testing.T) {
	t.Parallel()

	names, err := filepath.Glob(filepath.Join(fixtures, "*.json"))
	if err != nil || len(names) == 0 {
		t.Fatalf("no fixtures in %s: %v", fixtures, err)
	}

	for _, name := range names {
		body, err := os.ReadFile(name)
		if err != nil {
			t.Fatal(err)
		}

		if _, err := heater.ParseState(body); err != nil {
			t.Errorf("%s: %v", filepath.Base(name), err)
		}
	}
}

// A chamber sensor with no reading gives no temperature, not 0 °C.
func TestParseStateWithNoChamberReading(t *testing.T) {
	t.Parallel()

	got, err := heater.ParseState(readFixture(t, "setup_ap"))
	if err != nil {
		t.Fatalf("ParseState: %v", err)
	}

	if got.ChamberC != nil {
		t.Errorf("chamber: got %v, want no value", *got.ChamberC)
	}

	if got.ChamberStatus != "open" {
		t.Errorf("chamber status: got %q, want open", got.ChamberStatus)
	}
}

func TestParseStateRefusesADocumentThatIsNotV3(t *testing.T) {
	t.Parallel()

	for name, body := range map[string]string{
		"v2 document":    `{"api_version":2,"mode":"off"}`,
		"unknown mode":   `{"api_version":3,"device_id":"d","firmware":"f","mode":"boost","status":{"action":"off"},"target":{"effective_c":0},"sensors":{"chamber":{"temperature_c":20,"status":"ok"}}}`,
		"unknown action": `{"api_version":3,"device_id":"d","firmware":"f","mode":"off","status":{"action":"boiling"},"target":{"effective_c":0},"sensors":{"chamber":{"temperature_c":20,"status":"ok"}}}`,
		"no status":      `{"api_version":3,"device_id":"d","firmware":"f","mode":"off","target":{"effective_c":0},"sensors":{"chamber":{"temperature_c":20,"status":"ok"}}}`,
		"not JSON":       `<html>`,
		"empty":          ``,
	} {
		if _, err := heater.ParseState([]byte(body)); err == nil {
			t.Errorf("%s: ParseState gave no error", name)
		}
	}
}
