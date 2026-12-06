package discover

import (
	"testing"
)

// A packet comes from any device on the LAN. records.add must not panic, and heaters()
// gives only a private address.
func FuzzRecords(f *testing.F) {
	f.Add([]byte{})
	f.Add([]byte("not dns"))
	// A response with one PTR answer for _http._tcp.local.
	f.Add([]byte("\x00\x00\x84\x00\x00\x00\x00\x01\x00\x00\x00\x00\x05_http\x04_tcp\x05local\x00\x00\x0c\x00\x01\x00\x00\x00\x78\x00\x02\xc0\x0c"))

	f.Fuzz(func(t *testing.T, packet []byte) {
		r := newRecords()
		r.add(packet)

		for _, h := range r.heaters() {
			if !h.Addr.Addr().IsPrivate() {
				t.Errorf("a heater with the address %v", h.Addr)
			}
		}
	})
}
