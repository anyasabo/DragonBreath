package discover_test

import (
	"context"
	"net"
	"net/netip"
	"testing"
	"time"

	"golang.org/x/net/dns/dnsmessage"

	"github.com/anyasabo/dragonbreath-connect/internal/discover"
)

const (
	instance = "DragonBreath._http._tcp.local."
	apiV3    = "api=/api/v3"
	someID   = "device_id=a"
)

func name(t *testing.T, s string) dnsmessage.Name {
	t.Helper()

	n, err := dnsmessage.NewName(s)
	if err != nil {
		t.Fatal(err)
	}

	return n
}

// service is the records of one _http._tcp service, as the mdns component of ESP-IDF
// sends them: PTR in the answers, SRV, TXT and A in the additional records.
type service struct {
	instance, host string
	port           uint16
	addr           [4]byte
	txt            []string
}

func response(t *testing.T, services ...service) []byte {
	t.Helper()

	b := dnsmessage.NewBuilder(nil, dnsmessage.Header{Response: true, Authoritative: true})
	b.EnableCompression()

	must := func(err error) {
		t.Helper()

		if err != nil {
			t.Fatal(err)
		}
	}
	hdr := func(n string, typ dnsmessage.Type) dnsmessage.ResourceHeader {
		return dnsmessage.ResourceHeader{Name: name(t, n), Type: typ, Class: dnsmessage.ClassINET, TTL: 120}
	}

	must(b.StartAnswers())

	for _, s := range services {
		must(b.PTRResource(hdr("_http._tcp.local.", dnsmessage.TypePTR), dnsmessage.PTRResource{PTR: name(t, s.instance)}))
	}

	must(b.StartAdditionals())

	for _, s := range services {
		must(b.SRVResource(hdr(s.instance, dnsmessage.TypeSRV), dnsmessage.SRVResource{Target: name(t, s.host), Port: s.port}))
		must(b.TXTResource(hdr(s.instance, dnsmessage.TypeTXT), dnsmessage.TXTResource{TXT: s.txt}))
		must(b.AResource(hdr(s.host, dnsmessage.TypeA), dnsmessage.AResource{A: s.addr}))
		// The mdns component of ESP-IDF also sends AAAA and NSEC records. The browser skips
		// the types that it does not read.
		must(b.AAAAResource(hdr(s.host, dnsmessage.TypeAAAA), dnsmessage.AAAAResource{AAAA: [16]byte{0xfe, 0x80, 15: 1}}))
		must(b.UnknownResource(hdr(s.host, dnsmessage.Type(47)), dnsmessage.UnknownResource{Type: dnsmessage.Type(47), Data: []byte{0xc0, 0x0c, 0, 1, 0x40}}))
	}

	msg, err := b.Finish()
	must(err)

	return msg
}

// responder is a fake mDNS responder on the loopback interface. It answers each query for
// _http._tcp.local with each packet of `answers`. The test never sends a packet to the LAN.
func responder(t *testing.T, answers ...[]byte) net.Addr {
	t.Helper()

	var lc net.ListenConfig

	conn, err := lc.ListenPacket(t.Context(), "udp4", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}

	t.Cleanup(func() { _ = conn.Close() })

	go func() {
		buf := make([]byte, 1500)
		for {
			n, from, err := conn.ReadFrom(buf)
			if err != nil {
				return
			}

			var p dnsmessage.Parser

			hdr, err := p.Start(buf[:n])
			if err != nil || hdr.Response {
				continue
			}

			q, err := p.Question()
			if err != nil || q.Name.String() != "_http._tcp.local." || q.Type != dnsmessage.TypePTR {
				t.Errorf("query: got %v, want PTR _http._tcp.local.", q)

				continue
			}

			for _, a := range answers {
				_, _ = conn.WriteTo(a, from)
			}
		}
	}()

	return conn.LocalAddr()
}

func browse(t *testing.T, dst net.Addr) []discover.Heater {
	t.Helper()

	var lc net.ListenConfig

	conn, err := lc.ListenPacket(t.Context(), "udp4", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	defer func() { _ = conn.Close() }()

	ctx, cancel := context.WithTimeout(context.Background(), 300*time.Millisecond)
	defer cancel()

	found, err := discover.Browse(ctx, conn, dst)
	if err != nil {
		t.Fatalf("Browse: %v", err)
	}

	return found
}

func TestBrowseFindsTheHeaterByItsTXTRecords(t *testing.T) {
	t.Parallel()

	heater := service{
		instance: instance, host: "dragonbreath.local.", port: 80,
		addr: [4]byte{192, 168, 1, 10},
		txt:  []string{"product=dragonbreath", apiV3, "device_id=dragonbreath-a1b2c3", "fw=v1.4.0"},
	}
	printer := service{
		instance: "Printer._http._tcp.local.", host: "printer.local.", port: 80,
		addr: [4]byte{192, 168, 1, 20}, txt: []string{"path=/"},
	}
	// An older DragonBreath firmware: the service has no TXT records of I2.
	older := service{
		instance: "Old._http._tcp.local.", host: "old.local.", port: 80,
		addr: [4]byte{192, 168, 1, 30}, txt: []string{""},
	}

	found := browse(t, responder(t, response(t, heater, printer), response(t, older), []byte("not dns")))
	if len(found) != 1 {
		t.Fatalf("found %d heaters, want 1: %+v", len(found), found)
	}

	h := found[0]
	if h.DeviceID != "dragonbreath-a1b2c3" || h.Firmware != "v1.4.0" || h.Host != "dragonbreath.local." {
		t.Errorf("heater: %+v", h)
	}

	if want := netip.AddrPortFrom(netip.AddrFrom4([4]byte{192, 168, 1, 10}), 80); h.Addr != want {
		t.Errorf("address: got %v, want %v", h.Addr, want)
	}

	if got := h.URL().String(); got != "http://192.168.1.10:80" {
		t.Errorf("URL: got %s", got)
	}
}

// Two answers of one heater (the responder answers on each interface) give one heater.
func TestBrowseGivesEachHeaterOnce(t *testing.T) {
	t.Parallel()

	heater := service{
		instance: instance, host: "dragonbreath.local.", port: 80,
		addr: [4]byte{192, 168, 1, 10}, txt: []string{"product=dragonbreath", apiV3, someID},
	}

	found := browse(t, responder(t, response(t, heater), response(t, heater)))
	if len(found) != 1 {
		t.Fatalf("found %d heaters, want 1", len(found))
	}
}

// A heater with another API version is not used: the module reads only v3.
func TestBrowseSkipsAnotherAPIVersion(t *testing.T) {
	t.Parallel()

	v4 := service{
		instance: instance, host: "dragonbreath.local.", port: 80,
		addr: [4]byte{192, 168, 1, 10}, txt: []string{"product=dragonbreath", "api=/api/v4", someID},
	}

	if found := browse(t, responder(t, response(t, v4))); len(found) != 0 {
		t.Fatalf("found %+v, want none", found)
	}
}

func TestBrowseWithNoAnswerFindsNothing(t *testing.T) {
	t.Parallel()

	if found := browse(t, responder(t)); len(found) != 0 {
		t.Fatalf("found %+v", found)
	}
}

// Any device on the LAN can answer. An answer with an address that is not of a LAN (for
// example a public address, the loopback or the metadata address 169.254.169.254) is not
// used, so an answer cannot point the module at a service of the server or the internet.
func TestBrowseUsesOnlyAPrivateAddress(t *testing.T) {
	t.Parallel()

	for _, addr := range [][4]byte{{8, 8, 8, 8}, {127, 0, 0, 1}, {169, 254, 169, 254}, {0, 0, 0, 0}, {224, 0, 0, 251}} {
		h := service{
			instance: instance, host: "dragonbreath.local.", port: 80, addr: addr,
			txt: []string{"product=dragonbreath", apiV3, someID},
		}
		if found := browse(t, responder(t, response(t, h))); len(found) != 0 {
			t.Errorf("%v: found %+v, want none", addr, found)
		}
	}

	for _, addr := range [][4]byte{{10, 1, 2, 3}, {172, 16, 0, 9}, {192, 168, 1, 50}} {
		h := service{
			instance: instance, host: "dragonbreath.local.", port: 80, addr: addr,
			txt: []string{"product=dragonbreath", apiV3, someID},
		}
		if found := browse(t, responder(t, response(t, h))); len(found) != 1 {
			t.Errorf("%v: found %d heaters, want 1", addr, len(found))
		}
	}
}

// The heater serves port 80. An answer with another port is not used, so an answer cannot
// point the module at another service of a LAN host.
func TestBrowseUsesOnlyPort80(t *testing.T) {
	t.Parallel()

	h := service{
		instance: instance, host: "dragonbreath.local.", port: 22, addr: [4]byte{192, 168, 1, 10},
		txt: []string{"product=dragonbreath", apiV3, someID},
	}
	if found := browse(t, responder(t, response(t, h))); len(found) != 0 {
		t.Errorf("found %+v, want none", found)
	}
}
