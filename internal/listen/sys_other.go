//go:build !linux

package listen

import (
	"errors"
	"syscall"
)

var errUnsupported = errors.New("mesh interface listeners need Linux (SO_BINDTODEVICE); use the loopback address with tailscale serve or an SSH tunnel")

func ReadSystem() (System, error) { return System{}, errUnsupported }

func bindToDevice(name string) func(network, address string, c syscall.RawConn) error {
	return func(string, string, syscall.RawConn) error { return errUnsupported }
}
