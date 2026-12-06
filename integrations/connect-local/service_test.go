package main

import (
	"context"
	"encoding/json"
	"log/slog"
	"net/http"
	"net/http/httptest"
	"net/netip"
	"net/url"
	"os"
	"strings"
	"sync/atomic"
	"testing"
	"time"

	"github.com/anyasabo/dragonbreath-connect/internal/discover"
)

const printerID = "printer-1"

func fixture(t *testing.T, name string) []byte {
	t.Helper()

	body, err := os.ReadFile("../../api/fixtures/state/" + name + ".json")
	if err != nil {
		t.Fatal(err)
	}

	return body
}

// fakeHeater serves the fixture and counts the requests and the tokens that it gets.
type fakeHeater struct {
	srv      *httptest.Server
	requests atomic.Int32
	tokens   atomic.Int32
}

func newFakeHeater(t *testing.T, body []byte) *fakeHeater {
	t.Helper()

	f := &fakeHeater{}
	f.srv = httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		f.requests.Add(1)

		if r.Header.Get("Authorization") != "" {
			f.tokens.Add(1)
		}

		_, _ = w.Write(body)
	}))
	t.Cleanup(f.srv.Close)

	return f
}

func (f *fakeHeater) found() discover.Heater {
	u, _ := url.Parse(f.srv.URL)
	h := discover.Heater{Instance: "DragonBreath._http._tcp.local.", DeviceID: "dragonbreath-a1b2c3"}
	h.Addr = mustAddrPort(u.Host)

	return h
}

func mustAddrPort(s string) netip.AddrPort { return netip.MustParseAddrPort(s) }

func newTestService(s Settings, browse browseFunc) *service {
	svc := newService(slog.New(slog.DiscardHandler), browse)
	svc.configure(s)

	return svc
}

func get(t *testing.T, svc *service, path string) (*httptest.ResponseRecorder, map[string]any) {
	t.Helper()

	rec := httptest.NewRecorder()
	svc.routes().ServeHTTP(rec, httptest.NewRequestWithContext(t.Context(), http.MethodGet, path, nil))

	var body map[string]any
	if err := json.Unmarshal(rec.Body.Bytes(), &body); err != nil {
		t.Fatalf("%s: the body is not JSON: %q", path, rec.Body.String())
	}

	return rec, body
}

// code is the code of a refusal (RFC 9457), or "".
func code(body map[string]any) string {
	c, _ := body["code"].(string)

	return c
}

func noBrowse(t *testing.T) browseFunc {
	t.Helper()

	return func(context.Context) ([]discover.Heater, error) {
		t.Error("the module sent an mDNS query, but heater_url is set")

		return nil, nil
	}
}

func TestTheRouteGivesTheStateOfTheConfiguredHeater(t *testing.T) {
	t.Parallel()

	h := newFakeHeater(t, fixture(t, "auto_heating"))
	svc := newTestService(Settings{HeaterURL: h.srv.URL, Token: "t", Printer: printerID}, noBrowse(t))

	rec, body := get(t, svc, "/printers/"+printerID+"/heater")
	if rec.Code != http.StatusOK {
		t.Fatalf("status %d: %v", rec.Code, body)
	}

	if body["mode"] != "auto" || body["action"] != "heating" || body["chamber_c"] != 41.5 || body["target_c"] != 60.0 {
		t.Errorf("body: %v", body)
	}

	if h.tokens.Load() != 1 {
		t.Errorf("the configured heater got %d requests with a token, want 1", h.tokens.Load())
	}

	if strings.Contains(rec.Body.String(), `"t"`) || strings.Contains(rec.Body.String(), "token") {
		t.Errorf("the body tells the token: %s", rec.Body.String())
	}
}

// The card of another printer shows nothing: the module never shows the heater of one
// printer on the card of another.
func TestTheRouteRefusesAnotherPrinter(t *testing.T) {
	t.Parallel()

	h := newFakeHeater(t, fixture(t, "off"))
	svc := newTestService(Settings{HeaterURL: h.srv.URL, Printer: printerID}, noBrowse(t))

	rec, body := get(t, svc, "/printers/printer-2/heater")
	if rec.Code != http.StatusNotFound || !strings.HasSuffix(code(body), "NOT_THIS_PRINTER") {
		t.Fatalf("status %d: %v", rec.Code, body)
	}

	if h.requests.Load() != 0 {
		t.Error("the module asked the heater for the card of another printer")
	}
}

// With no printer set, the module has no printer to show the heater on.
func TestTheRouteWithNoPrinterSet(t *testing.T) {
	t.Parallel()

	svc := newTestService(Settings{}, noBrowse(t))

	rec, body := get(t, svc, "/printers/"+printerID+"/heater")
	if rec.Code != http.StatusNotFound || !strings.HasSuffix(code(body), "NOT_THIS_PRINTER") {
		t.Fatalf("status %d: %v", rec.Code, body)
	}
}

func TestDiscoveryFindsTheHeaterAndSendsNoToken(t *testing.T) {
	t.Parallel()

	h := newFakeHeater(t, fixture(t, "manual"))

	var browses atomic.Int32

	svc := newTestService(Settings{Token: "control-token", Printer: printerID}, func(context.Context) ([]discover.Heater, error) {
		browses.Add(1)

		return []discover.Heater{h.found()}, nil
	})
	svc.cacheFor = 0

	for range 3 {
		rec, body := get(t, svc, "/printers/"+printerID+"/heater")
		if rec.Code != http.StatusOK || body["mode"] != "heat" {
			t.Fatalf("status %d: %v", rec.Code, body)
		}
	}

	if browses.Load() != 1 {
		t.Errorf("the module sent %d mDNS queries, want 1: it keeps the address", browses.Load())
	}

	// The control token goes only to the heater_url that the operator wrote. Any device on
	// the LAN can answer an mDNS query.
	if h.tokens.Load() != 0 {
		t.Errorf("a discovered heater got the token %d times", h.tokens.Load())
	}
}

func TestDiscoveryErrors(t *testing.T) {
	t.Parallel()

	a := discover.Heater{Instance: "A._http._tcp.local.", Addr: mustAddrPort("192.0.2.1:80")}
	b := discover.Heater{Instance: "B._http._tcp.local.", Addr: mustAddrPort("192.0.2.2:80")}

	for name, tc := range map[string]struct {
		found  []discover.Heater
		status int
		code   string
	}{
		"no heater":   {nil, http.StatusServiceUnavailable, "HEATER_NOT_FOUND"},
		"two heaters": {[]discover.Heater{a, b}, http.StatusConflict, "HEATERS_AMBIGUOUS"},
	} {
		svc := newTestService(Settings{Printer: printerID}, func(context.Context) ([]discover.Heater, error) { return tc.found, nil })

		rec, body := get(t, svc, "/printers/"+printerID+"/heater")
		if rec.Code != tc.status || !strings.HasSuffix(code(body), tc.code) {
			t.Errorf("%s: status %d: %v", name, rec.Code, body)
		}
	}
}

// After a discovered heater stops to answer, the next request asks again: the heater can
// get a new address from DHCP.
func TestDiscoveryAsksAgainAfterTheHeaterIsGone(t *testing.T) {
	t.Parallel()

	h := newFakeHeater(t, fixture(t, "off"))
	gone := h.found()
	h.srv.Close()

	h2 := newFakeHeater(t, fixture(t, "off"))

	var browses atomic.Int32

	svc := newTestService(Settings{Printer: printerID}, func(context.Context) ([]discover.Heater, error) {
		if browses.Add(1) == 1 {
			return []discover.Heater{gone}, nil
		}

		return []discover.Heater{h2.found()}, nil
	})
	svc.cacheFor = 0

	if rec, _ := get(t, svc, "/printers/"+printerID+"/heater"); rec.Code != http.StatusGatewayTimeout {
		t.Fatalf("status %d, want 504", rec.Code)
	}

	if rec, body := get(t, svc, "/printers/"+printerID+"/heater"); rec.Code != http.StatusOK {
		t.Fatalf("status %d: %v", rec.Code, body)
	}
}

func TestHeaterErrorsGiveTheirCodes(t *testing.T) {
	t.Parallel()

	for name, tc := range map[string]struct {
		h      http.HandlerFunc
		status int
		code   string
	}{
		"wrong token": {func(w http.ResponseWriter, _ *http.Request) { w.WriteHeader(http.StatusForbidden) }, http.StatusBadGateway, "HEATER_REFUSED_TOKEN"},
		"no v3":       {func(w http.ResponseWriter, _ *http.Request) { w.WriteHeader(http.StatusNotFound) }, http.StatusBadGateway, "HEATER_HAS_NO_V3"},
		"not a state": {func(w http.ResponseWriter, _ *http.Request) { _, _ = w.Write([]byte("<html>")) }, http.StatusBadGateway, "HEATER_STATE_UNREADABLE"},
	} {
		srv := httptest.NewServer(tc.h)
		svc := newTestService(Settings{HeaterURL: srv.URL, Printer: printerID}, noBrowse(t))

		rec, body := get(t, svc, "/printers/"+printerID+"/heater")
		if rec.Code != tc.status || !strings.HasSuffix(code(body), tc.code) {
			t.Errorf("%s: status %d: %v", name, rec.Code, body)
		}

		srv.Close()
	}
}

// Each card of each open browser asks. The httpd of the heater serves one request at a
// time, so the module sends at most one request at a time and keeps an answer for a short
// time.
func TestManyCardsGiveOneRequestToTheHeater(t *testing.T) {
	t.Parallel()

	h := newFakeHeater(t, fixture(t, "auto_armed"))
	svc := newTestService(Settings{HeaterURL: h.srv.URL, Printer: printerID}, noBrowse(t))
	svc.cacheFor = time.Minute

	done := make(chan int, 20)
	for range 20 {
		go func() {
			rec := httptest.NewRecorder()
			svc.routes().ServeHTTP(rec, httptest.NewRequestWithContext(t.Context(), http.MethodGet, "/printers/"+printerID+"/heater", nil))
			done <- rec.Code
		}()
	}

	for range 20 {
		if code := <-done; code != http.StatusOK {
			t.Errorf("status %d", code)
		}
	}

	if h.requests.Load() != 1 {
		t.Errorf("the heater got %d requests, want 1", h.requests.Load())
	}
}

func TestConfigureRefusesABadHeaterURL(t *testing.T) {
	t.Parallel()

	for _, u := range []string{"dragonbreath.local", "https://dragonbreath.local", "ftp://x", "http://", "http://user:pw@x", "http://x/api", "http://x?q=1", "http://x:8080"} {
		if err := (Settings{HeaterURL: u}).validate(); err == nil {
			t.Errorf("%q: validate gave no error", u)
		}
	}

	for _, u := range []string{"", "http://dragonbreath.local", "http://192.168.1.50", "http://[fd00::1]:80/"} {
		if err := (Settings{HeaterURL: u}).validate(); err != nil {
			t.Errorf("%q: %v", u, err)
		}
	}
}

func TestOtherPathsGiveRouteNotFound(t *testing.T) {
	t.Parallel()

	svc := newTestService(Settings{}, noBrowse(t))

	rec, body := get(t, svc, "/printers")
	if rec.Code != http.StatusNotFound || !strings.HasSuffix(code(body), "ROUTE_NOT_FOUND") {
		t.Fatalf("status %d: %v", rec.Code, body)
	}
}

func getCtx(ctx context.Context, svc *service, path string) int {
	rec := httptest.NewRecorder()
	svc.routes().ServeHTTP(rec, httptest.NewRequestWithContext(ctx, http.MethodGet, path, nil))

	return rec.Code
}

// The heater has one limiter of failed tokens for all clients. After a refusal, the module
// does not send the token again until the settings change, so the lockout can end.
func TestARefusedTokenIsNotSentAgain(t *testing.T) {
	t.Parallel()

	var requests atomic.Int32

	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, _ *http.Request) {
		requests.Add(1)
		w.WriteHeader(http.StatusForbidden)
	}))
	t.Cleanup(srv.Close)

	set := Settings{HeaterURL: srv.URL, Token: "wrong", Printer: printerID}
	svc := newTestService(set, noBrowse(t))
	svc.cacheFor = 0

	for range 3 {
		if rec, body := get(t, svc, "/printers/"+printerID+"/heater"); !strings.HasSuffix(code(body), "HEATER_REFUSED_TOKEN") {
			t.Fatalf("status %d: %v", rec.Code, body)
		}
	}

	if requests.Load() != 1 {
		t.Errorf("the heater got the refused token %d times, want 1", requests.Load())
	}

	svc.configure(set)
	get(t, svc, "/printers/"+printerID+"/heater")

	if requests.Load() != 2 {
		t.Errorf("after new settings, the heater got %d requests, want 2", requests.Load())
	}
}

// A failure is kept as long as an answer: each card of each browser does not send a new
// request to a heater that does not answer.
func TestAFailureIsKeptForTheCacheTime(t *testing.T) {
	t.Parallel()

	var requests atomic.Int32

	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, _ *http.Request) {
		requests.Add(1)
		w.WriteHeader(http.StatusInternalServerError)
	}))
	t.Cleanup(srv.Close)

	svc := newTestService(Settings{HeaterURL: srv.URL, Printer: printerID}, noBrowse(t))
	svc.cacheFor = time.Minute

	var browses atomic.Int32

	none := newTestService(Settings{Printer: printerID}, func(context.Context) ([]discover.Heater, error) {
		browses.Add(1)

		return nil, nil
	})
	none.cacheFor = time.Minute

	for range 3 {
		get(t, svc, "/printers/"+printerID+"/heater")
		get(t, none, "/printers/"+printerID+"/heater")
	}

	if requests.Load() != 1 || browses.Load() != 1 {
		t.Errorf("%d requests and %d mDNS queries, want 1 and 1", requests.Load(), browses.Load())
	}
}

// A request that the browser cancels says nothing about the heater: the module keeps the
// address. Each other error of a discovered heater forgets it, because DHCP can give the
// address to another device.
func TestTheDiscoveredAddress(t *testing.T) {
	t.Parallel()

	h := newFakeHeater(t, fixture(t, "off"))

	var browses atomic.Int32

	svc := newTestService(Settings{Printer: printerID}, func(context.Context) ([]discover.Heater, error) {
		browses.Add(1)

		return []discover.Heater{h.found()}, nil
	})
	svc.cacheFor = 0

	cancelled, cancel := context.WithCancel(t.Context())
	cancel()
	getCtx(cancelled, svc, "/printers/"+printerID+"/heater")

	if code := getCtx(t.Context(), svc, "/printers/"+printerID+"/heater"); code != http.StatusOK || browses.Load() != 1 {
		t.Fatalf("status %d and %d mDNS queries, want 200 and 1", code, browses.Load())
	}

	other := httptest.NewServer(http.NotFoundHandler())
	t.Cleanup(other.Close)

	svc.mu.Lock()
	svc.found, _ = url.Parse(other.URL)
	svc.mu.Unlock()

	getCtx(t.Context(), svc, "/printers/"+printerID+"/heater")

	if code := getCtx(t.Context(), svc, "/printers/"+printerID+"/heater"); code != http.StatusOK || browses.Load() != 2 {
		t.Errorf("status %d and %d mDNS queries, want 200 and 2", code, browses.Load())
	}
}

// A slow heater does not stop the answer for the card of another printer.
func TestASlowHeaterDoesNotBlockAnotherPrinter(t *testing.T) {
	t.Parallel()

	arrived := make(chan struct{})
	release := make(chan struct{})
	srv := httptest.NewServer(http.HandlerFunc(func(_ http.ResponseWriter, _ *http.Request) {
		close(arrived)
		<-release
	}))
	t.Cleanup(srv.Close)
	t.Cleanup(func() { close(release) })

	svc := newTestService(Settings{HeaterURL: srv.URL, Printer: printerID}, noBrowse(t))

	go getCtx(t.Context(), svc, "/printers/"+printerID+"/heater")
	<-arrived

	done := make(chan int, 1)

	go func() { done <- getCtx(t.Context(), svc, "/printers/printer-2/heater") }()

	select {
	case code := <-done:
		if code != http.StatusNotFound {
			t.Errorf("status %d, want 404", code)
		}
	case <-time.After(time.Second):
		t.Error("the card of another printer waited for the slow heater")
	}
}
