package main

import (
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rand"
	"crypto/tls"
	"crypto/x509"
	"crypto/x509/pkix"
	"encoding/pem"
	"math/big"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

func writeCert(t *testing.T, dir, cn string) (string, string) {
	t.Helper()
	k, _ := ecdsa.GenerateKey(elliptic.P256(), rand.Reader)
	tpl := &x509.Certificate{SerialNumber: big.NewInt(time.Now().UnixNano()), Subject: pkix.Name{CommonName: cn},
		NotBefore: time.Now().Add(-time.Hour), NotAfter: time.Now().Add(time.Hour), IPAddresses: []net.IP{net.ParseIP("127.0.0.1")}}
	der, err := x509.CreateCertificate(rand.Reader, tpl, tpl, &k.PublicKey, k)
	if err != nil {
		t.Fatal(err)
	}
	kd, _ := x509.MarshalECPrivateKey(k)
	cert, key := filepath.Join(dir, "cert.pem"), filepath.Join(dir, "key.pem")
	os.WriteFile(cert, pem.EncodeToMemory(&pem.Block{Type: "CERTIFICATE", Bytes: der}), 0o644)
	os.WriteFile(key, pem.EncodeToMemory(&pem.Block{Type: "EC PRIVATE KEY", Bytes: kd}), 0o600)
	return cert, key
}

// Mesh listeners speak TLS with the given certificate, refuse a key others can read, and
// pick up a renewed certificate without a restart.
func TestMeshTLS(t *testing.T) {
	dir := t.TempDir()
	cert, key := writeCert(t, dir, "first")
	os.Chmod(key, 0o644)
	if _, err := meshTLS(cert, key); err == nil || !strings.Contains(err.Error(), "chmod 600") {
		t.Fatalf("a world-readable key was taken: %v", err)
	}
	os.Chmod(key, 0o600)
	if _, err := meshTLS(cert, ""); err == nil {
		t.Fatal("a certificate without its key was taken")
	}
	wrap, err := meshTLS(cert, key)
	if err != nil {
		t.Fatal(err)
	}
	l, _ := net.Listen("tcp", "127.0.0.1:0")
	srv := &http.Server{Handler: http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { w.Write([]byte("ok")) })}
	go srv.Serve(wrap(l))
	defer srv.Close()
	name := func() string {
		c, err := tls.Dial("tcp", l.Addr().String(), &tls.Config{InsecureSkipVerify: true})
		if err != nil {
			t.Fatal(err)
		}
		defer c.Close()
		return c.ConnectionState().PeerCertificates[0].Subject.CommonName
	}
	if n := name(); n != "first" {
		t.Fatalf("served %q", n)
	}
	if c, err := net.Dial("tcp", l.Addr().String()); err == nil { // plain http gets nothing useful
		c.Write([]byte("GET / HTTP/1.1\r\nHost: x\r\n\r\n"))
		buf := make([]byte, 64)
		c.SetReadDeadline(time.Now().Add(2 * time.Second))
		n, _ := c.Read(buf)
		if strings.Contains(string(buf[:n]), "200 OK") {
			t.Fatal("plain http answered on a TLS listener")
		}
		c.Close()
	}
	time.Sleep(10 * time.Millisecond)
	writeCert(t, dir, "renewed")
	future := time.Now().Add(time.Minute)
	os.Chtimes(cert, future, future)
	checkEvery = 0
	t.Cleanup(func() { checkEvery = time.Minute })
	if n := name(); n != "renewed" {
		t.Fatalf("after renewal served %q", n)
	}
}
