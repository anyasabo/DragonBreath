package main

import (
	"context"
	"encoding/json"
	"fmt"
	"log/slog"
	"net"
	"reflect"
	"slices"
	"strings"
	"testing"
	"time"

	"go.yaml.in/yaml/v3"

	"github.com/prusa3d/prusa-connect/sdk/manifest"
	"github.com/prusa3d/prusa-connect/sdk/routesapi"
	"github.com/prusa3d/prusa-connect/sdk/wirerpc"

	"github.com/anyasabo/dragonbreath-connect/internal/heater"
)

func jsonNames(t reflect.Type) []string {
	var out []string

	for f := range t.Fields() {
		name, _, _ := strings.Cut(f.Tag.Get("json"), ",")
		out = append(out, name)
	}

	slices.Sort(out)

	return out
}

// The host reads module.yaml with the parser of the SDK. Each option is a field of
// Settings, and each field of Settings is an option.
func TestTheManifestIsValidAndNamesEachSetting(t *testing.T) {
	t.Parallel()

	if _, err := manifest.Parse("module.yaml", manifestYAML, yaml.Unmarshal); err != nil {
		t.Fatalf("the SDK refuses module.yaml: %v", err)
	}

	var doc struct {
		Options []struct {
			Key string `yaml:"key"`
		} `yaml:"options"`
	}
	if err := yaml.Unmarshal(manifestYAML, &doc); err != nil {
		t.Fatal(err)
	}

	keys := make([]string, 0, len(doc.Options))
	for _, o := range doc.Options {
		keys = append(keys, o.Key)
	}

	slices.Sort(keys)

	if want := jsonNames(reflect.TypeFor[Settings]()); !slices.Equal(keys, want) {
		t.Errorf("the options are %v, the fields of Settings are %v", keys, want)
	}

	if name != "dragonbreath" || release == "" {
		t.Errorf("name %q and version %q from the manifest", name, release)
	}
}

// openapi.json tells the fields and the codes of heater.Summary. heater/contract_test.go
// ties the codes to api/openapi.yaml of the firmware.
func TestTheFragmentFollowsTheCode(t *testing.T) {
	t.Parallel()

	if _, err := routesapi.Describe(wirerpc.Info{Name: name, Version: release, Contract: wirerpc.Contract}, openAPI); err != nil {
		t.Fatalf("the SDK refuses openapi.json: %v", err)
	}

	var doc struct {
		Paths map[string]map[string]struct {
			Responses map[string]struct {
				Content map[string]struct {
					Schema struct {
						Required   []string `json:"required"`
						Properties map[string]struct {
							Enum []string `json:"enum"`
						} `json:"properties"`
					} `json:"schema"`
				} `json:"content"`
			} `json:"responses"`
		} `json:"paths"`
	}
	if err := json.Unmarshal(openAPI, &doc); err != nil {
		t.Fatal(err)
	}

	schema := doc.Paths["/printers/{device}/heater"]["get"].Responses["200"].Content["application/json"].Schema

	props := make([]string, 0, len(schema.Properties))
	for p := range schema.Properties {
		props = append(props, p)
	}

	slices.Sort(props)

	if want := jsonNames(reflect.TypeFor[heater.Summary]()); !slices.Equal(props, want) {
		t.Errorf("the fragment has the fields %v, heater.Summary has %v", props, want)
	}

	if got, want := schema.Properties["mode"].Enum, heater.Modes(); !slices.Equal(got, texts(want)) {
		t.Errorf("mode: the fragment has %v, the code has %v", got, want)
	}

	if got, want := schema.Properties["action"].Enum, heater.Actions(); !slices.Equal(got, texts(want)) {
		t.Errorf("action: the fragment has %v, the code has %v", got, want)
	}

	for _, r := range schema.Required {
		if r == "reason" {
			t.Error("reason is required, but the module leaves it out while the heater heats")
		}
	}
}

func texts[T ~string](values []T) []string {
	out := make([]string, 0, len(values))
	for _, v := range values {
		out = append(out, string(v))
	}

	return out
}

// The process speaks the wire protocol of the SDK: the host asks what it is, then sends
// the settings. A bad heater_url refuses the configuration.
func TestTheProcessAnswersTheHost(t *testing.T) {
	t.Parallel()

	hostEnd, childEnd := net.Pipe()
	t.Cleanup(func() { _ = hostEnd.Close(); _ = childEnd.Close() })

	ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
	t.Cleanup(cancel)

	child, err := wirerpc.NewConn(childEnd, wirerpc.Options{Role: wirerpc.RoleChild, Methods: methods(newService(slog.New(slog.DiscardHandler), nil))})
	if err != nil {
		t.Fatal(err)
	}

	host, err := wirerpc.NewConn(hostEnd, wirerpc.Options{Role: wirerpc.RoleHost})
	if err != nil {
		t.Fatal(err)
	}

	go func() { _ = child.Serve(ctx) }()
	go func() { _ = host.Serve(ctx) }()

	raw, err := host.Call(ctx, wirerpc.MethodInfo, nil)
	if err != nil {
		t.Fatalf("plugin.info: %v", err)
	}

	var info wirerpc.Info
	if err := json.Unmarshal(raw, &info); err != nil {
		t.Fatal(err)
	}

	if info.Name != "dragonbreath" || !slices.Contains(info.Serves, wirerpc.MethodConfigure) {
		t.Errorf("plugin.info: %+v", info)
	}

	configure := func(config string) error {
		if _, err := host.Call(ctx, wirerpc.MethodConfigure, wirerpc.Settings{Config: json.RawMessage(config)}); err != nil {
			return fmt.Errorf("plugin.configure: %w", err)
		}

		return nil
	}

	for _, bad := range []string{`{"heater_url":"https://x"}`, `{"heater":"x"}`} {
		if err := configure(bad); err == nil {
			t.Errorf("plugin.configure took %s", bad)
		}
	}

	if err := configure(`{"heater_url":"http://192.168.1.50","printer":"p","token":"t"}`); err != nil {
		t.Errorf("plugin.configure: %v", err)
	}
}
