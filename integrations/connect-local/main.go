// Command dragonbreath is a module of Prusa Connect Local (roadmap I3 of the DragonBreath
// firmware). It reads the state of a DragonBreath chamber heater and serves it to the card
// of the printer.
//
// # The route
//
//	GET /printers/{device}/heater   the chamber, the mode and the action of the heater
//
// The path is relative to the mount, so a caller reaches it at
// /api/v1/modules/com.github.aux.anyasabo.dragonbreath-connect/printers/{device}/heater.
// The host checks the permission of the caller. The module sends no command to the heater.
//
// # Settings
//
// module.yaml has each setting: printer, heater_url and token. The host sends them on
// plugin.configure before the first request.
//
// # The heater
//
// The module reads GET /api/v3/state of the heater (api/openapi.yaml of the firmware). If
// heater_url is empty, it finds the heater with one mDNS query for _http._tcp.local and the
// TXT records product=dragonbreath and api=/api/v3 (roadmap I2). Then it sends no token.
package main

import (
	"context"
	_ "embed"
	"fmt"
	"log/slog"
	"os"
	"os/signal"
	"strings"
	"syscall"

	"github.com/prusa3d/prusa-connect/sdk/extension"
	"github.com/prusa3d/prusa-connect/sdk/routesapi"
	"github.com/prusa3d/prusa-connect/sdk/wire"
	"github.com/prusa3d/prusa-connect/sdk/wirerpc"
)

// manifestYAML is module.yaml. The host refuses a process whose name or version is not the
// one of the manifest that it installed, so the process reads both from the manifest.
//
//go:embed module.yaml
var manifestYAML []byte

// openAPI is the fragment of the routes. The host serves it under the mount.
//
//go:embed openapi.json
var openAPI []byte

var (
	name    = manifestScalar(manifestYAML, "name")
	release = extension.Version(manifestScalar(manifestYAML, "version"))
)

// manifestScalar is the value of a top-level "key: value" line of the manifest.
func manifestScalar(document []byte, key string) string {
	for line := range strings.SplitSeq(string(document), "\n") {
		value, found := strings.CutPrefix(line, key+":")
		if !found {
			continue
		}

		if comment := strings.Index(value, " #"); comment >= 0 {
			value = value[:comment]
		}

		return strings.Trim(strings.TrimSpace(value), `"'`)
	}

	return ""
}

func main() {
	if err := run(); err != nil {
		fmt.Fprintf(os.Stderr, "%s: %v\n", name, err)
		os.Exit(1)
	}
}

// run writes the handshake line and serves frames until the host closes the channel.
func run() error {
	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
	defer stop()

	line, err := wire.Handshake{
		Protocol: wire.ProtocolMajor,
		MinMinor: wire.MinMinor,
		MaxMinor: wire.MaxMinor,
		Address:  wire.StdioAddress,
	}.Line()
	if err != nil {
		return fmt.Errorf("render the handshake: %w", err)
	}

	if _, err = os.Stdout.WriteString(line); err != nil {
		return fmt.Errorf("write the handshake: %w", err)
	}

	conn, err := wirerpc.NewConn(stdio{}, wirerpc.Options{
		Role:    wirerpc.RoleChild,
		Methods: methods(newService(newLogger(), browseLAN)),
	})
	if err != nil {
		return fmt.Errorf("build the session: %w", err)
	}

	fmt.Fprintf(os.Stderr, "%s %s is serving on stdio as pid %d\n", name, release, os.Getpid())

	if err = conn.Serve(ctx); err != nil {
		return fmt.Errorf("serve: %w", err)
	}

	return nil
}

// methods is the lifecycle set and the call that carries the routes.
func methods(svc *service) wirerpc.Methods {
	return wirerpc.Methods{
		wirerpc.MethodInfo: func(context.Context, wirerpc.Call) (any, error) {
			return routesapi.Describe(wirerpc.Info{
				Name:     name,
				Version:  release,
				Contract: wirerpc.Contract,
				Serves:   []wirerpc.Method{wirerpc.MethodConfigure},
			}, openAPI)
		},
		wirerpc.MethodConfigure: wirerpc.Configure(func(_ context.Context, sent Settings) error {
			if err := sent.validate(); err != nil {
				return err
			}

			svc.configure(sent)

			return nil
		}),
		wirerpc.MethodShutdown: func(context.Context, wirerpc.Call) (any, error) {
			fmt.Fprintf(os.Stderr, "%s was asked to stop\n", name)

			return nil, nil
		},
		routesapi.MethodServe: routesapi.Serve(svc.routes()),
	}
}

// stdio is the channel of the host. Close closes the reading half.
type stdio struct{}

// The errors are not wrapped, because a reader compares io.EOF with ==.

func (stdio) Read(p []byte) (int, error)  { return os.Stdin.Read(p) }   //nolint:wrapcheck // see above
func (stdio) Write(p []byte) (int, error) { return os.Stdout.Write(p) } //nolint:wrapcheck // see above
func (stdio) Close() error                { return os.Stdin.Close() }   //nolint:wrapcheck // see above

// newLogger writes JSON lines to stderr, which the host keeps in its log. The keys follow
// the Elastic Common Schema: @timestamp, log.level and message.
func newLogger() *slog.Logger {
	return slog.New(slog.NewJSONHandler(os.Stderr, &slog.HandlerOptions{
		ReplaceAttr: func(groups []string, a slog.Attr) slog.Attr {
			if len(groups) != 0 {
				return a
			}

			switch a.Key {
			case slog.TimeKey:
				a.Key = "@timestamp"
			case slog.LevelKey:
				a.Key = "log.level"
			case slog.MessageKey:
				a.Key = "message"
			}

			return a
		},
	})).With(slog.String("service.name", name), slog.String("service.version", string(release)))
}
