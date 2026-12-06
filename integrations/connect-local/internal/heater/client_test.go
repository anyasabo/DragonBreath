package heater_test

import (
	"context"
	"errors"
	"net/http"
	"net/http/httptest"
	"net/url"
	"strings"
	"testing"
	"time"

	"github.com/anyasabo/dragonbreath-connect/internal/heater"
)

func serve(t *testing.T, h http.HandlerFunc) *url.URL {
	t.Helper()

	srv := httptest.NewServer(h)
	t.Cleanup(srv.Close)

	u, err := url.Parse(srv.URL)
	if err != nil {
		t.Fatal(err)
	}

	return u
}

func TestClientReadsTheStateWithTheBearerToken(t *testing.T) {
	t.Parallel()

	body := readFixture(t, "auto_heating")
	base := serve(t, func(w http.ResponseWriter, r *http.Request) {
		if r.Method != http.MethodGet || r.URL.Path != "/api/v3/state" {
			t.Errorf("request: got %s %s, want GET /api/v3/state", r.Method, r.URL.Path)
		}

		if got := r.Header.Get("Authorization"); got != "Bearer s3cret" {
			t.Errorf("Authorization: got %q", got)
		}

		w.Header().Set("Content-Type", "application/json")
		_, _ = w.Write(body)
	})

	c := heater.Client{HTTP: http.DefaultClient, Base: base, Token: "s3cret"}

	got, err := c.State(context.Background())
	if err != nil {
		t.Fatalf("State: %v", err)
	}

	if got.Action != heater.ActionHeating {
		t.Errorf("action: got %s", got.Action)
	}
}

func TestClientWithNoTokenSendsNoAuthorization(t *testing.T) {
	t.Parallel()

	body := readFixture(t, "off")
	base := serve(t, func(w http.ResponseWriter, r *http.Request) {
		if _, ok := r.Header["Authorization"]; ok {
			t.Error("a request with no token has an Authorization header")
		}

		_, _ = w.Write(body)
	})

	if _, err := (heater.Client{HTTP: http.DefaultClient, Base: base}).State(context.Background()); err != nil {
		t.Fatalf("State: %v", err)
	}
}

func TestClientErrors(t *testing.T) {
	t.Parallel()

	tests := []struct {
		name string
		h    http.HandlerFunc
		want error
	}{
		{"read_auth is on and the token is wrong", func(w http.ResponseWriter, _ *http.Request) {
			w.WriteHeader(http.StatusForbidden)
			_, _ = w.Write([]byte(`{"error":"auth_failed"}`))
		}, heater.ErrAuth},
		{"the device locks the token", func(w http.ResponseWriter, _ *http.Request) {
			w.WriteHeader(http.StatusTooManyRequests)
		}, heater.ErrAuth},
		{"an old firmware with no v3", func(w http.ResponseWriter, _ *http.Request) {
			w.WriteHeader(http.StatusNotFound)
		}, heater.ErrNoV3},
		{"another device answers", func(w http.ResponseWriter, _ *http.Request) {
			_, _ = w.Write([]byte(`<html>router</html>`))
		}, heater.ErrNotState},
		{"a body that is too large", func(w http.ResponseWriter, _ *http.Request) {
			_, _ = w.Write([]byte(`{"api_version":3,"x":"` + strings.Repeat("a", 70<<10) + `"}`))
		}, heater.ErrNotState},
		{"a server error", func(w http.ResponseWriter, _ *http.Request) {
			w.WriteHeader(http.StatusInternalServerError)
		}, heater.ErrUnreachable},
	}
	for _, tc := range tests {
		t.Run(tc.name, func(t *testing.T) {
			t.Parallel()

			c := heater.Client{HTTP: http.DefaultClient, Base: serve(t, tc.h), Token: "t"}
			if _, err := c.State(context.Background()); !errors.Is(err, tc.want) {
				t.Errorf("got %v, want %v", err, tc.want)
			}
		})
	}
}

func TestClientTimesOut(t *testing.T) {
	t.Parallel()

	release := make(chan struct{})
	base := serve(t, func(_ http.ResponseWriter, _ *http.Request) { <-release })
	t.Cleanup(func() { close(release) })

	c := heater.Client{HTTP: http.DefaultClient, Base: base, Timeout: 50 * time.Millisecond}
	if _, err := c.State(context.Background()); !errors.Is(err, heater.ErrUnreachable) {
		t.Errorf("got %v, want ErrUnreachable", err)
	}
}

func TestClientDoesNotFollowARedirect(t *testing.T) {
	t.Parallel()

	other := serve(t, func(_ http.ResponseWriter, _ *http.Request) {
		t.Error("the client followed a redirect, and sent the token to another host")
	})
	base := serve(t, func(w http.ResponseWriter, r *http.Request) {
		http.Redirect(w, r, other.String()+"/api/v3/state", http.StatusFound)
	})

	c := heater.NewClient(base, "t")
	if _, err := c.State(context.Background()); !errors.Is(err, heater.ErrUnreachable) {
		t.Errorf("got %v, want ErrUnreachable", err)
	}
}
