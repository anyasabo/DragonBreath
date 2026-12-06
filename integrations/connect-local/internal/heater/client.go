package heater

import (
	"context"
	"errors"
	"fmt"
	"io"
	"net/http"
	"net/url"
	"time"
)

// The errors of Client.State. A caller tells them apart with errors.Is.
var (
	// ErrAuth: the heater refused the token (403, read_auth is on), or locked it (429).
	ErrAuth = errors.New("the heater refused the token")
	// ErrNoV3: the device has no API v3 (404): an older firmware, or another device.
	ErrNoV3 = errors.New("the device has no DragonBreath API v3")
	// ErrUnreachable: no answer, a timeout, a redirect or another HTTP status.
	ErrUnreachable = errors.New("the heater did not answer")
)

const (
	// DefaultTimeout is the time for one request. The httpd of the heater serves one
	// request at a time, and a state document is about 1.4 KB.
	DefaultTimeout = 5 * time.Second
	// maxBody is the largest state document that the client reads. A document is about
	// 1.4 KB, so a larger body is not a state document.
	maxBody = 64 << 10
)

// Client reads the state of one heater.
type Client struct {
	HTTP *http.Client
	// Base is the address of the heater, for example http://dragonbreath.local.
	Base *url.URL
	// Token is the bearer token. Empty sends no Authorization header.
	Token string
	// Timeout is the time for one request. 0 is DefaultTimeout.
	Timeout time.Duration
}

// NewClient gives a Client that never follows a redirect: a redirect must not send
// the token to another host.
func NewClient(base *url.URL, token string) Client {
	return Client{
		HTTP: &http.Client{
			CheckRedirect: func(*http.Request, []*http.Request) error { return http.ErrUseLastResponse },
		},
		Base:  base,
		Token: token,
	}
}

// State reads GET /api/v3/state.
func (c Client) State(ctx context.Context) (Summary, error) {
	timeout := c.Timeout
	if timeout == 0 {
		timeout = DefaultTimeout
	}

	ctx, cancel := context.WithTimeout(ctx, timeout)
	defer cancel()

	u := c.Base.JoinPath("/api/v3/state")

	req, err := http.NewRequestWithContext(ctx, http.MethodGet, u.String(), nil)
	if err != nil {
		return Summary{}, fmt.Errorf("%w: %w", ErrUnreachable, err)
	}

	req.Header.Set("Accept", "application/json")

	if c.Token != "" {
		req.Header.Set("Authorization", "Bearer "+c.Token)
	}

	resp, err := c.HTTP.Do(req)
	if err != nil {
		return Summary{}, fmt.Errorf("%w: %w", ErrUnreachable, err)
	}

	defer func() { _ = resp.Body.Close() }()

	if err := statusError(resp.StatusCode); err != nil {
		return Summary{}, err
	}

	body, err := io.ReadAll(io.LimitReader(resp.Body, maxBody+1))
	if err != nil {
		return Summary{}, fmt.Errorf("%w: %w", ErrUnreachable, err)
	}

	if len(body) > maxBody {
		return Summary{}, fmt.Errorf("%w: the body is larger than %d bytes", ErrNotState, maxBody)
	}

	return ParseState(body)
}

// statusError is the error of an HTTP status, or nil for 200.
func statusError(status int) error {
	switch status {
	case http.StatusOK:
		return nil
	case http.StatusForbidden, http.StatusTooManyRequests:
		return fmt.Errorf("%w: HTTP %d", ErrAuth, status)
	case http.StatusNotFound:
		return ErrNoV3
	default:
		return fmt.Errorf("%w: HTTP %d", ErrUnreachable, status)
	}
}
