// Package mobile: встроенный Tailscale для приложения-пульта (собирается gomobile).
package mobile

import (
	"context"
	"net"
	"os"
	"sync"

	"github.com/wlynxg/anet"
	"tailscale.com/net/netmon"

	"obslink/proxy"
)

var (
	lock    sync.Mutex
	current func() (string, string)
	port    int
)

// Начиная с Android 11 стандартный список сетевых интерфейсов Go недоступен.
func interfaces() ([]netmon.Interface, error) {
	list, err := anet.Interfaces()
	if err != nil {
		return nil, err
	}
	result := make([]netmon.Interface, 0, len(list))
	for i := range list {
		addrs, err := anet.InterfaceAddrsByInterface(&list[i])
		if err != nil {
			continue
		}
		result = append(result, netmon.Interface{Interface: &list[i], AltAddrs: addrs})
	}
	return result, nil
}

// Start поднимает узел и локальный порт, который ведёт на OBS домашнего компьютера.
func Start(dir string) (int, error) {
	lock.Lock()
	defer lock.Unlock()
	if current != nil {
		return port, nil
	}
	os.Setenv("HOME", dir)
	netmon.RegisterInterfaceGetter(interfaces)
	node := proxy.NewNode(dir, "obs-phone")
	if err := node.Start(); err != nil {
		return 0, err
	}
	listener, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		node.Close()
		return 0, err
	}
	go proxy.Serve(listener, func(ctx context.Context) (net.Conn, error) {
		return node.Dial(ctx, "tcp", proxy.PCName+":4455")
	})
	port = listener.Addr().(*net.TCPAddr).Port
	current = func() (string, string) { return proxy.State(node) }
	return port, nil
}

// Status возвращает "состояние|ссылка для входа".
func Status() string {
	lock.Lock()
	defer lock.Unlock()
	if current == nil {
		return "Stopped|"
	}
	state, url := current()
	return state + "|" + url
}
