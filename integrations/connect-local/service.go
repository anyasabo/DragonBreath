package main

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"log/slog"
	"net"
	"net/http"
	"net/url"
	"slices"
	"sync"
	"sync/atomic"
	"time"

	"github.com/prusa3d/prusa-connect/sdk/fault"

	"github.com/anyasabo/dragonbreath-connect/internal/discover"
	"github.com/anyasabo/dragonbreath-connect/internal/heater"
)

// Settings is the config block of the instance. The host merges it over the defaults of
// module.yaml and sends it on plugin.configure.
type Settings struct {
	// HeaterURL is the address of the heater, for example http://192.168.1.50. Empty
	// finds the heater with one mDNS query.
	HeaterURL string `json:"heater_url"`
	// Token is the control token of the heater. The module sends it only to HeaterURL.
	Token string `json:"token"`
	// Printer is the ID of the printer in Prusa Connect. Only its card shows the heater.
	Printer string `json:"printer"`
}

var errBadHeaterURL = errors.New("heater_url must be http://HOST")

// validate refuses a heater_url that is not a plain http address of a host. The heater
// serves only plain HTTP on port 80, the port of the egress entry of module.yaml. The path
// is always /api/v3/state.
func (s Settings) validate() error {
	if s.HeaterURL == "" {
		return nil
	}

	u, err := url.Parse(s.HeaterURL)
	if err != nil {
		return fmt.Errorf("%w: %w", errBadHeaterURL, err)
	}

	plain := u.Scheme == "http" && u.Hostname() != "" && u.User == nil && u.RawQuery == "" && u.Fragment == ""
	if !plain || !slices.Contains([]string{"", "80"}, u.Port()) || !slices.Contains([]string{"", "/"}, u.Path) {
		return fmt.Errorf("%w: %q", errBadHeaterURL, s.HeaterURL)
	}

	return nil
}

// browseFunc finds the heaters on the LAN.
type browseFunc func(ctx context.Context) ([]discover.Heater, error)

// browseLAN sends one mDNS query from an ephemeral port and waits for the answers.
func browseLAN(ctx context.Context) ([]discover.Heater, error) {
	var lc net.ListenConfig

	conn, err := lc.ListenPacket(ctx, "udp4", ":0")
	if err != nil {
		return nil, fmt.Errorf("open a UDP socket: %w", err)
	}

	defer func() { _ = conn.Close() }()

	ctx, cancel := context.WithTimeout(ctx, browseTime)
	defer cancel()

	found, err := discover.Browse(ctx, conn, discover.Group)
	if err != nil {
		return nil, fmt.Errorf("mDNS: %w", err)
	}

	return found, nil
}

const (
	// browseTime is the time to wait for mDNS answers.
	browseTime = 1500 * time.Millisecond
	// defaultCacheFor is the time that the module keeps an answer of the heater. Each open
	// browser asks for each card, and the httpd of the heater serves one request at a time.
	defaultCacheFor = 2 * time.Second
)

// service holds the settings and the address of the heater.
type service struct {
	log      *slog.Logger
	browse   browseFunc
	cacheFor time.Duration

	// settings is read without mu, so that a card of another printer does not wait for
	// a slow heater.
	settings atomic.Pointer[Settings]

	// mu makes the requests to the heater one at a time, and protects the fields below.
	mu           sync.Mutex
	found        *url.URL // the address from mDNS, nil until a query finds one heater
	last         heater.Summary
	lastFault    *fault.Fault
	lastAt       time.Time
	tokenRefused bool // the heater refused the token of these settings
}

func newService(log *slog.Logger, browse browseFunc) *service {
	s := &service{log: log, browse: browse, cacheFor: defaultCacheFor}
	s.settings.Store(&Settings{})

	return s
}

// configure takes new settings and forgets what the module knows of the old ones.
func (s *service) configure(set Settings) {
	s.settings.Store(&set)

	s.mu.Lock()
	defer s.mu.Unlock()

	s.found = nil
	s.lastAt = time.Time{}
	s.tokenRefused = false
}

// printer is the ID of the printer that shows the heater.
func (s *service) printer() string { return s.settings.Load().Printer }

// state gives the state of the heater, or its fault. The module keeps both for cacheFor,
// so that the cards of many browsers send one request.
func (s *service) state(ctx context.Context) (heater.Summary, *fault.Fault) {
	s.mu.Lock()
	defer s.mu.Unlock()

	if !s.lastAt.IsZero() && time.Since(s.lastAt) < s.cacheFor {
		return s.last, s.lastFault
	}

	sum, refused := s.ask(ctx)
	if ctx.Err() != nil {
		// The caller left. The answer says nothing about the heater, so keep nothing.
		return heater.Summary{}, HeaterUnreachable.New("the request was cancelled")
	}

	s.last, s.lastFault, s.lastAt = sum, refused, time.Now()

	return sum, refused
}

// ask sends one request to the heater. s.mu is held.
func (s *service) ask(ctx context.Context) (heater.Summary, *fault.Fault) {
	set := s.settings.Load()

	// The heater has one limiter of failed tokens for all its clients. If the module sends
	// a refused token again, the lockout does not end, and the other clients get 429.
	if s.tokenRefused {
		return heater.Summary{}, HeaterRefusedToken.New("the heater refused the token of these settings")
	}

	client, discovered, refused := s.client(ctx, set)
	if refused != nil {
		return heater.Summary{}, refused
	}

	sum, err := client.State(ctx)
	if err == nil {
		return sum, nil
	}

	if ctx.Err() != nil {
		return heater.Summary{}, HeaterUnreachable.New("the request was cancelled")
	}

	s.log.WarnContext(ctx, "the heater did not give its state",
		slog.String("event.code", "heater_state_failed"), slog.String("url.full", client.Base.String()),
		slog.Bool("heater.discovered", discovered), slog.String("error.message", err.Error()))

	if discovered {
		// DHCP can give the address to another device: ask mDNS again next time.
		s.found = nil
	}

	if errors.Is(err, heater.ErrAuth) && client.Token != "" {
		s.tokenRefused = true
	}

	return heater.Summary{}, heaterFault(err)
}

// client gives the client of the configured heater, or of the one heater that mDNS finds.
// The control token goes only to the address that the operator wrote, because any device
// on the LAN can answer an mDNS query. s.mu is held.
func (s *service) client(ctx context.Context, set *Settings) (heater.Client, bool, *fault.Fault) {
	if set.HeaterURL != "" {
		u, _ := url.Parse(set.HeaterURL) // configure checked it

		return heater.NewClient(u, set.Token), false, nil
	}

	if s.found == nil {
		found, err := s.browse(ctx)
		s.log.InfoContext(ctx, "mDNS query for the heater",
			slog.String("event.code", "heater_discovery"), slog.Int("heater.count", len(found)))

		if err != nil {
			return heater.Client{}, true, HeaterNotFound.New(err.Error())
		}

		switch len(found) {
		case 0:
			return heater.Client{}, true, HeaterNotFound.New("no heater answered the mDNS query")
		case 1:
			s.found = found[0].URL()
		default:
			return heater.Client{}, true, HeatersAmbiguous.New(fmt.Sprintf("%d heaters answered", len(found))).
				With(fault.IntParam("count", int64(len(found))))
		}
	}

	return heater.NewClient(s.found, ""), true, nil
}

func heaterFault(err error) *fault.Fault {
	switch {
	case errors.Is(err, heater.ErrAuth):
		return HeaterRefusedToken.New(err.Error())
	case errors.Is(err, heater.ErrNoV3):
		return HeaterHasNoV3.New(err.Error())
	case errors.Is(err, heater.ErrNotState):
		return HeaterStateUnreadable.New(err.Error())
	default:
		return HeaterUnreachable.New(err.Error())
	}
}

// routes is the HTTP surface of the module. The paths are relative to its mount.
func (s *service) routes() http.Handler {
	mux := http.NewServeMux()

	mux.HandleFunc("GET /printers/{device}/heater", func(w http.ResponseWriter, r *http.Request) {
		device := r.PathValue("device")
		if p := s.printer(); p == "" || p != device {
			refuse(w, r, NotThisPrinter.New("the heater is not set for the printer "+device).
				With(fault.StringParam("device", device)))

			return
		}

		sum, refused := s.state(r.Context())
		if refused != nil {
			refuse(w, r, refused)

			return
		}

		w.Header().Set("Content-Type", "application/json")
		w.Header().Set("Cache-Control", "no-store")
		_ = json.NewEncoder(w).Encode(sum)
	})

	mux.HandleFunc("/", func(w http.ResponseWriter, r *http.Request) {
		refuse(w, r, RouteNotFound.New("this module serves no route at "+r.URL.Path).
			With(fault.StringParam("path", r.URL.Path)))
	})

	return mux
}
