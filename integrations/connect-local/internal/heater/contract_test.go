package heater_test

import (
	"os"
	"slices"
	"testing"

	"go.yaml.in/yaml/v3"

	"github.com/anyasabo/dragonbreath-connect/internal/heater"
)

// contract is api/openapi.yaml of the firmware repository: the one source of API v3 (D25).
const contract = "../../../../api/openapi.yaml"

// node is a part of the YAML document.
type node = map[string]any

func schema(t *testing.T, doc node, path ...string) node {
	t.Helper()

	cur := doc
	for _, key := range path {
		next, ok := cur[key].(node)
		if !ok {
			t.Fatalf("the contract has no object at %v (stops at %q)", path, key)
		}

		cur = next
	}

	return cur
}

func enum(t *testing.T, doc node, name string) []string {
	t.Helper()

	values, ok := schema(t, doc, "components", "schemas", name)["enum"].([]any)
	if !ok {
		t.Fatalf("the schema %s has no enum", name)
	}

	out := make([]string, 0, len(values))
	for _, v := range values {
		s, ok := v.(string)
		if !ok {
			t.Fatalf("the enum %s has a value that is not a string: %v", name, v)
		}

		out = append(out, s)
	}

	return out
}

func texts[T ~string](values []T) []string {
	out := make([]string, 0, len(values))
	for _, v := range values {
		out = append(out, string(v))
	}

	return out
}

// The types of package heater follow the contract: each code that the module knows, and
// each field that ParseState reads. A new code or a renamed field fails here, so a change
// of the API is found in this repository before a person sees a wrong card.
func TestTheTypesFollowTheContract(t *testing.T) {
	t.Parallel()

	body, err := os.ReadFile(contract)
	if err != nil {
		t.Fatalf("read the contract: %v", err)
	}

	var doc node
	if err := yaml.Unmarshal(body, &doc); err != nil {
		t.Fatalf("parse the contract: %v", err)
	}

	if got := enum(t, doc, "Mode"); !slices.Equal(got, texts(heater.Modes())) {
		t.Errorf("Mode: the contract has %v, the module has %v", got, heater.Modes())
	}

	if got := enum(t, doc, "Action"); !slices.Equal(got, texts(heater.Actions())) {
		t.Errorf("Action: the contract has %v, the module has %v", got, heater.Actions())
	}

	if v := schema(t, doc, "components", "schemas", "State", "properties", "api_version")["const"]; v != heater.APIVersion {
		t.Errorf("api_version: the contract has %v, the module reads %d", v, heater.APIVersion)
	}

	state := schema(t, doc, "components", "schemas", "State")
	required, _ := state["required"].([]any)

	for _, field := range []string{"api_version", "device_id", "firmware", "mode", "status", "target", "sensors"} {
		if !slices.Contains(required, any(field)) {
			t.Errorf("State.%s is not required in the contract", field)
		}
	}

	schema(t, state, "properties", "target", "properties", "effective_c")
	schema(t, state, "properties", "sensors", "properties", "chamber")

	for _, field := range []string{"action", "reason"} {
		schema(t, doc, "components", "schemas", "Status", "properties", field)
	}

	for _, field := range []string{"temperature_c", "status"} {
		schema(t, doc, "components", "schemas", "Sensor", "properties", field)
	}
}
