// Package discover finds DragonBreath heaters on the LAN with one mDNS query (roadmap I2).
//
// The heater announces the service _http._tcp with the TXT records product=dragonbreath,
// api=/api/v3, device_id and fw. Browse sends one PTR query for _http._tcp.local from an
// ephemeral port, so a responder answers with unicast to that port (RFC 6762 6.7, legacy
// unicast). Thus the module needs no listen grant for UDP 5353 and shares no socket with
// another mDNS stack on the host.
//
// The library: golang.org/x/net/dns/dnsmessage reads and writes the DNS messages. A full
// mDNS library (a resolver with caches and a socket on port 5353) does more than one
// query needs.
package discover

import (
	"context"
	"errors"
	"fmt"
	"net"
	"net/netip"
	"net/url"
	"slices"
	"strings"
	"time"

	"golang.org/x/net/dns/dnsmessage"
)

// Group is the mDNS group address and port of IPv4 (RFC 6762).
var Group = &net.UDPAddr{IP: net.IPv4(224, 0, 0, 251), Port: 5353} //nolint:mnd // the address of RFC 6762

const (
	service  = "_http._tcp.local."
	httpPort = 80
)

// Heater is one heater that answered.
type Heater struct {
	// Instance is the name of the service instance, for example "DragonBreath._http._tcp.local.".
	Instance string `json:"instance"`
	// Host is the mDNS host name, for example "dragonbreath.local.".
	Host string `json:"host"`
	// Addr is the IPv4 address and the port of the HTTP server.
	Addr     netip.AddrPort `json:"addr"`
	DeviceID string         `json:"device_id"`
	Firmware string         `json:"firmware"`
}

// URL is the base address of the API of the heater.
func (h Heater) URL() *url.URL {
	return &url.URL{Scheme: "http", Host: h.Addr.String()}
}

// query is the PTR query for _http._tcp.local with the QU bit: a unicast answer.
func query() ([]byte, error) {
	n, err := dnsmessage.NewName(service)
	if err != nil {
		return nil, fmt.Errorf("the name of the service: %w", err)
	}

	const unicastResponse = dnsmessage.Class(1 << 15)

	b := dnsmessage.NewBuilder(nil, dnsmessage.Header{})
	if err := b.StartQuestions(); err != nil {
		return nil, fmt.Errorf("the query: %w", err)
	}

	if err := b.Question(dnsmessage.Question{Name: n, Type: dnsmessage.TypePTR, Class: dnsmessage.ClassINET | unicastResponse}); err != nil {
		return nil, fmt.Errorf("the query: %w", err)
	}

	msg, err := b.Finish()
	if err != nil {
		return nil, fmt.Errorf("the query: %w", err)
	}

	return msg, nil
}

// Browse sends one query to dst (Group on a LAN) and collects the answers until ctx
// ends. It gives each heater with the TXT records product=dragonbreath and api=/api/v3,
// once, in the order of the instance names. A packet that is not a valid answer, and an
// address that is not private (RFC 1918), are skipped.
func Browse(ctx context.Context, conn net.PacketConn, dst net.Addr) ([]Heater, error) {
	q, err := query()
	if err != nil {
		return nil, err
	}

	if _, err := conn.WriteTo(q, dst); err != nil {
		return nil, fmt.Errorf("send the mDNS query: %w", err)
	}

	deadline, ok := ctx.Deadline()
	if !ok {
		deadline = time.Now().Add(2 * time.Second) //nolint:mnd // the time to wait for answers
	}

	if err := conn.SetReadDeadline(deadline); err != nil {
		return nil, fmt.Errorf("set the read deadline: %w", err)
	}

	recs := newRecords()
	buf := make([]byte, 9000) //nolint:mnd // the largest mDNS packet (RFC 6762 17)

	for ctx.Err() == nil {
		n, _, err := conn.ReadFrom(buf)

		var ne net.Error
		if errors.As(err, &ne) && ne.Timeout() {
			break
		}

		if err != nil {
			return nil, fmt.Errorf("read the mDNS answers: %w", err)
		}

		recs.add(buf[:n])
	}

	return recs.heaters(), nil
}

// records is what the answers tell, by name.
type records struct {
	ptr map[string][]string
	srv map[string]dnsmessage.SRVResource
	txt map[string][]string
	a   map[string]netip.Addr
}

func newRecords() *records {
	return &records{
		ptr: map[string][]string{},
		srv: map[string]dnsmessage.SRVResource{},
		txt: map[string][]string{},
		a:   map[string]netip.Addr{},
	}
}

// add reads one packet: the answers and the additional records. It stops at the first
// error, because the parser of dnsmessage does not move past a record that it cannot read.
// (Before, a record of another type in the additional records gave an endless loop.)
func (r *records) add(msg []byte) {
	var p dnsmessage.Parser

	hdr, err := p.Start(msg)
	if err != nil || !hdr.Response || p.SkipAllQuestions() != nil {
		return
	}

	r.section(&p, p.AnswerHeader, p.SkipAnswer)

	if p.SkipAllAuthorities() != nil {
		return
	}

	r.section(&p, p.AdditionalHeader, p.SkipAdditional)
}

// section reads the records of one section with next, until the end or an error.
func (r *records) section(p *dnsmessage.Parser, next func() (dnsmessage.ResourceHeader, error), skip func() error) {
	for {
		h, err := next()
		if err != nil || r.resource(p, h, skip) != nil {
			return
		}
	}
}

// resource reads one record, or skips it with skip, the function of its section.
func (r *records) resource(p *dnsmessage.Parser, h dnsmessage.ResourceHeader, skip func() error) error {
	name := strings.ToLower(h.Name.String())

	var err error

	switch h.Type { //nolint:exhaustive // skip reads the other types
	case dnsmessage.TypePTR:
		var ptr dnsmessage.PTRResource
		if ptr, err = p.PTRResource(); err == nil {
			r.ptr[name] = append(r.ptr[name], strings.ToLower(ptr.PTR.String()))
		}
	case dnsmessage.TypeSRV:
		var srv dnsmessage.SRVResource
		if srv, err = p.SRVResource(); err == nil {
			r.srv[name] = srv
		}
	case dnsmessage.TypeTXT:
		var txt dnsmessage.TXTResource
		if txt, err = p.TXTResource(); err == nil {
			r.txt[name] = txt.TXT
		}
	case dnsmessage.TypeA:
		var a dnsmessage.AResource
		if a, err = p.AResource(); err == nil {
			r.a[name] = netip.AddrFrom4(a.A)
		}
	default:
		err = skip()
	}

	return err
}

// txtValue gives the value of key in TXT strings ("key=value"), or "".
func txtValue(txt []string, key string) string {
	for _, s := range txt {
		if k, v, ok := strings.Cut(s, "="); ok && strings.EqualFold(k, key) {
			return v
		}
	}

	return ""
}

func (r *records) heaters() []Heater {
	var out []Heater

	// One heater can answer more than once (once on each interface).
	instances := slices.Compact(slices.Sorted(slices.Values(r.ptr[service])))

	for _, instance := range instances {
		txt := r.txt[instance]
		if txtValue(txt, "product") != "dragonbreath" || txtValue(txt, "api") != "/api/v3" {
			continue
		}

		// The heater serves port 80, the port of the egress entry of module.yaml.
		srv, ok := r.srv[instance]
		if !ok || srv.Port != httpPort {
			continue
		}

		host := strings.ToLower(srv.Target.String())

		// Any device on the LAN can answer. Use only an address of a LAN (RFC 1918), so that
		// an answer cannot point the module at the loopback interface, at a metadata service
		// or at the internet. An answer can still point it at port 80 of another LAN host,
		// for example the server: the module then sends a GET with no token, and refuses
		// the body if it is not a v3 state.
		addr, ok := r.a[host]
		if !ok || !addr.IsPrivate() {
			continue
		}

		out = append(out, Heater{
			Instance: instance,
			Host:     host,
			Addr:     netip.AddrPortFrom(addr, srv.Port),
			DeviceID: txtValue(txt, "device_id"),
			Firmware: txtValue(txt, "fw"),
		})
	}

	slices.SortFunc(out, func(a, b Heater) int { return strings.Compare(a.Instance, b.Instance) })

	return out
}
