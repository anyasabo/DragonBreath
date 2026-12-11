// Package heater reads the state of a DragonBreath chamber heater from its API v3
// (api/openapi.yaml of the firmware repository): GET /api/v3/state.
//
// The module reads only what the card of a printer shows: the chamber, the mode, the
// action and the target. The types below follow the schema State of the contract.
// contract_test.go checks each field and each code against api/openapi.yaml, so a
// change of the contract fails a test here.
package heater

import (
	"encoding/json"
	"errors"
	"fmt"
	"slices"
)

// APIVersion is the major version of the API that this package reads.
const APIVersion = 3

// Mode is the schema Mode of the contract.
type Mode string

// The values of Mode.
const (
	ModeOff  Mode = "off"
	ModeAuto Mode = "auto"
	ModeHeat Mode = "heat"
	ModeDry  Mode = "dry"
	// ModeFanOnly runs the blower with no heat.
	ModeFanOnly Mode = "fan_only"
)

// Modes is each value of Mode, in the order of the contract.
func Modes() []Mode { return []Mode{ModeOff, ModeAuto, ModeHeat, ModeDry, ModeFanOnly} }

// Action is the schema Action of the contract: what the heater does now.
type Action string

// The values of Action.
const (
	ActionOff         Action = "off"
	ActionIdle        Action = "idle"
	ActionWaiting     Action = "waiting"
	ActionHeating     Action = "heating"
	ActionHolding     Action = "holding"
	ActionDrying      Action = "drying"
	ActionCoolingDown Action = "cooling_down"
	ActionFiltering   Action = "filtering"
	ActionFault       Action = "fault"
)

// Actions is each value of Action, in the order of the contract.
func Actions() []Action {
	return []Action{
		ActionOff, ActionIdle, ActionWaiting, ActionHeating, ActionHolding,
		ActionDrying, ActionCoolingDown, ActionFiltering, ActionFault,
	}
}

// Summary is the part of the state that the module shows.
type Summary struct {
	DeviceID string `json:"device_id"`
	Firmware string `json:"firmware"`
	Mode     Mode   `json:"mode"`
	Action   Action `json:"action"`
	// Reason is the code of the reason for no heat, or empty while the heater heats.
	Reason string `json:"reason,omitempty"`
	// ChamberC is the chamber temperature, or nil if the sensor has no reading.
	ChamberC *float64 `json:"chamber_c"`
	// ChamberStatus is the schema SensorStatus: "ok", or why the sensor has no reading.
	ChamberStatus string `json:"chamber_status"`
	// TargetC is the target that the heater uses now (target.effective_c). 0 is no heat,
	// and nil is no valid value.
	TargetC *float64 `json:"target_c"`
}

// state is the part of the schema State that ParseState reads.
type state struct {
	APIVersion int    `json:"api_version"`
	DeviceID   string `json:"device_id"`
	Firmware   string `json:"firmware"`
	Mode       Mode   `json:"mode"`
	Status     *struct {
		Action Action  `json:"action"`
		Reason *string `json:"reason"`
	} `json:"status"`
	Target *struct {
		EffectiveC *float64 `json:"effective_c"`
	} `json:"target"`
	Sensors *struct {
		Chamber struct {
			TemperatureC *float64 `json:"temperature_c"`
			Status       string   `json:"status"`
		} `json:"chamber"`
	} `json:"sensors"`
}

// ErrNotState is the error of a body that is not a v3 state document.
var ErrNotState = errors.New("not a DragonBreath API v3 state document")

// ParseState reads a body of GET /api/v3/state. A body of another API version, with an
// unknown mode or action, or with a missing object fails with ErrNotState: the module
// never shows a guess.
func ParseState(body []byte) (Summary, error) {
	var s state
	if err := json.Unmarshal(body, &s); err != nil {
		return Summary{}, fmt.Errorf("%w: %w", ErrNotState, err)
	}

	switch {
	case s.APIVersion != APIVersion:
		return Summary{}, fmt.Errorf("%w: api_version is %d", ErrNotState, s.APIVersion)
	case s.Status == nil || s.Target == nil || s.Sensors == nil:
		return Summary{}, fmt.Errorf("%w: status, target or sensors is missing", ErrNotState)
	case !slices.Contains(Modes(), s.Mode):
		return Summary{}, fmt.Errorf("%w: unknown mode %q", ErrNotState, s.Mode)
	case !slices.Contains(Actions(), s.Status.Action):
		return Summary{}, fmt.Errorf("%w: unknown action %q", ErrNotState, s.Status.Action)
	case s.DeviceID == "":
		return Summary{}, fmt.Errorf("%w: device_id is empty", ErrNotState)
	}

	sum := Summary{
		DeviceID:      s.DeviceID,
		Firmware:      s.Firmware,
		Mode:          s.Mode,
		Action:        s.Status.Action,
		ChamberC:      s.Sensors.Chamber.TemperatureC,
		ChamberStatus: s.Sensors.Chamber.Status,
		TargetC:       s.Target.EffectiveC,
	}
	if s.Status.Reason != nil {
		sum.Reason = *s.Status.Reason
	}

	return sum, nil
}
