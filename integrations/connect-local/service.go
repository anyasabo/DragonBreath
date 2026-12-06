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

	// mu also makes the requests to the heater one at a time.
	mu       sync.Mutex
	settings Settings
	found    *url.URL // the address from mDNS, nil until a query finds one heater
	last     heater.Summary
	lastAt   time.Time
}

func newService(log *slog.Logger, browse browseFunc) *service {
	return &service{log: log, browse: browse, cacheFor: defaultCacheFor}
}

// configure takes new settings and forgets the address and the answer of the old ones.
func (s *service) configure(set Settings) {
	s.mu.Lock()
	defer s.mu.Unlock()

	s.settings = set
	s.found = nil
	s.lastAt = time.Time{}
}

// printer is the ID of the printer that shows the heater.
func (s *service) printer() string {
	s.mu.Lock()
	defer s.mu.Unlock()

	return s.settings.Printer
}

// state gives the state of the heater, from the cache or from one request.
func (s *service) state(ctx context.Context) (heater.Summary, *fault.Fault) {
	s.mu.Lock()
	defer s.mu.Unlock()

	if !s.lastAt.IsZero() && time.Since(s.lastAt) < s.cacheFor {
		return s.last, nil
	}

	client, discovered, refused := s.client(ctx)
	if refused != nil {
		return heater.Summary{}, refused
	}

	sum, err := client.State(ctx)
	if err != nil {
		s.log.WarnContext(ctx, "the heater did not give its state",
			slog.String("event.code", "heater_state_failed"), slog.String("url.full", client.Base.String()),
			slog.Bool("heater.discovered", discovered), slog.String("error.message", err.Error()))

		if discovered && errors.Is(err, heater.ErrUnreachable) {
			// The heater can get a new address from DHCP: ask again next time.
			s.found = nil
		}

		return heater.Summary{}, heaterFault(err)
	}

	s.last, s.lastAt = sum, time.Now()

	return sum, nil
}

// client gives the client of the configured heater, or of the one heater that mDNS finds.
// The control token goes only to the address that the operator wrote, because any device
// on the LAN can answer an mDNS query. s.mu is held.
func (s *service) client(ctx context.Context) (heater.Client, bool, *fault.Fault) {
	if s.settings.HeaterURL != "" {
		u, _ := url.Parse(s.settings.HeaterURL) // configure checked it

		return heater.NewClient(u, s.settings.Token), false, nil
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
