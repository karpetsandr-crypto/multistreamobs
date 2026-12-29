// Package mobile: встроенный Tailscale для приложения-пульта (собирается gomobile).
package mobile

import (
	"context"
	"net"
	"os"
	"sync"
	"sync/atomic"

	"github.com/wlynxg/anet"
	"tailscale.com/net/netmon"

	"obslink/proxy"
)

var (
	lock    sync.Mutex
	current func() (string, string)
	port    int
	target  atomic.Value // имя компьютера в сети Tailscale
)

// SetTarget выбирает компьютер, к которому ведут новые соединения.
func SetTarget(name string) {
	target.Store(name)
}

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

// Start поднимает узел и локальный порт, который ведёт на OBS выбранного компьютера.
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
		name, _ := target.Load().(string)
		if name == "" {
			name = proxy.PCName
		}
		return node.Dial(ctx, "tcp", net.JoinHostPort(name, "4455"))
	})
	port = listener.Addr().(*net.TCPAddr).Port
	current = func() (string, string) {
		state, url, _ := proxy.State(node)
		return state, url
	}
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
