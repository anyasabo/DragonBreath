// The codes this module refuses a caller with. Each one has its documentation, as the
// SDK requires: what went wrong, what to do, and if a retry can work.

package main

import (
	"encoding/json"
	"fmt"
	"net/http"

	"github.com/prusa3d/prusa-connect/sdk/fault"
)

// faultDomain is the namespace of this module, which the host makes from the Go module path
// github.com/anyasabo/dragonbreath-connect.
var faultDomain = mustDomain("com.github.aux.anyasabo.dragonbreath-connect")

// The codes of the heater redact the detail: it has the address of the heater. The log of
// the module keeps it.
var (
	// RouteNotFound is a path that this module does not serve.
	RouteNotFound = fault.Register(faultDomain, "ROUTE_NOT_FOUND", http.StatusNotFound, fault.Document(
		"This module does not serve that path",
		"Read openapi.json. Each path in it is relative to the mount of the module.",
		fault.RetryNever, fault.ShowDetail, "path",
	))
	// NotThisPrinter: the heater is not set for this printer. The card shows nothing.
	NotThisPrinter = fault.Register(faultDomain, "NOT_THIS_PRINTER", http.StatusNotFound, fault.Document(
		"The heater is not set for this printer",
		"Write the ID of the printer in the setting printer of the module.",
		fault.RetryNever, fault.ShowDetail, "device",
	))
	// HeaterNotFound: heater_url is empty, and no heater answered the mDNS query.
	HeaterNotFound = fault.Register(faultDomain, "HEATER_NOT_FOUND", http.StatusServiceUnavailable, fault.Document(
		"No DragonBreath heater answered on the LAN",
		"Make sure that the heater is on and on the LAN of the server, or write its address in the setting heater_url.",
		fault.RetryAllowed, fault.RedactDetail,
	))
	// HeatersAmbiguous: more than one heater answered, so the module cannot select one.
	HeatersAmbiguous = fault.Register(faultDomain, "HEATERS_AMBIGUOUS", http.StatusConflict, fault.Document(
		"More than one DragonBreath heater answered on the LAN",
		"Write the address of the heater of this printer in the setting heater_url.",
		fault.RetryNever, fault.ShowDetail, "count",
	))
	// HeaterRefusedToken: the heater refused the token (403) or locked it (429).
	HeaterRefusedToken = fault.Register(faultDomain, "HEATER_REFUSED_TOKEN", http.StatusBadGateway, fault.Document(
		"The heater refused the token",
		"Write the control token of the heater in the setting token. The heater locks a token for a time after failed attempts.",
		fault.RetryNever, fault.RedactDetail,
	))
	// HeaterHasNoV3: the device has no API v3: an older firmware, or another device.
	HeaterHasNoV3 = fault.Register(faultDomain, "HEATER_HAS_NO_V3", http.StatusBadGateway, fault.Document(
		"The device has no DragonBreath API v3",
		"Update the firmware of the heater, or make sure that heater_url is the address of the heater.",
		fault.RetryNever, fault.RedactDetail,
	))
	// HeaterStateUnreadable: the answer is not a v3 state document that this release knows.
	HeaterStateUnreadable = fault.Register(faultDomain, "HEATER_STATE_UNREADABLE", http.StatusBadGateway, fault.Document(
		"The answer of the heater is not a state that this module can read",
		"Update this module. A newer firmware can send a code that this release does not know.",
		fault.RetryAllowed, fault.RedactDetail,
	))
	// HeaterUnreachable: no answer in time, or an HTTP error.
	HeaterUnreachable = fault.Register(faultDomain, "HEATER_UNREACHABLE", http.StatusGatewayTimeout, fault.Document(
		"The heater did not answer",
		"Make sure that the heater is on and that the server can reach it.",
		fault.RetryAllowed, fault.RedactDetail,
	))
)

func mustDomain(name string) fault.Domain {
	domain, err := fault.NewDomain(name)
	if err != nil {
		panic(fmt.Sprintf("%s is not a fault domain: %v", name, err))
	}

	return domain
}

// refuse writes one refusal in the form of RFC 9457.
func refuse(w http.ResponseWriter, r *http.Request, raised *fault.Fault) {
	problem := raised.ProblemJSON(r.URL.Path)

	w.Header().Set("Content-Type", "application/problem+json")
	w.WriteHeader(problem.Status)

	_ = json.NewEncoder(w).Encode(problem) //nolint:errchkjson // the status is sent, so an error has no other place to go
}
