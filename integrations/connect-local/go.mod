module github.com/anyasabo/dragonbreath-connect

// The minimum Go version: the one of the Prusa Connect SDK. mise.toml of the repository
// pins the toolchain (the latest stable Go).
go 1.26.11

require (
	github.com/prusa3d/prusa-connect/sdk v0.0.0
	go.yaml.in/yaml/v3 v3.0.6
	golang.org/x/net v0.65.0
)

// Until the SDK is published as a Go module, check.sh puts a checkout of Prusa Connect at
// CORE_REF in .core/. Remove these lines when `go get` can fetch the SDK.
replace github.com/prusa3d/prusa-connect/sdk => ./.core/sdk
