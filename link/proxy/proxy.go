// Package proxy пересылает TCP-соединения между обычной сетью и встроенным Tailscale.
package proxy

import (
	"context"
	"io"
	"net"
	"os"
	"strings"
	"time"

	"tailscale.com/tsnet"
)

// Имя, под которым компьютер с OBS виден в вашей сети Tailscale.
const PCName = "obs-pc"

func NewNode(dir, hostname string) *tsnet.Server {
	os.Setenv("TS_LOGS_DIR", dir)
	return &tsnet.Server{Dir: dir, Hostname: hostname, Logf: func(string, ...any) {}, UserLogf: func(string, ...any) {}}
}

// Serve принимает соединения и пересылает каждое туда, куда ведёт dial.
func Serve(l net.Listener, dial func(context.Context) (net.Conn, error)) {
	for {
		in, err := l.Accept()
		if err != nil {
			return
		}
		go func() {
			defer in.Close()
			ctx, cancel := context.WithTimeout(context.Background(), 15*time.Second)
			defer cancel()
			out, err := dial(ctx)
			if err != nil {
				return
			}
			defer out.Close()
			done := make(chan struct{}, 2)
			go func() { io.Copy(out, in); done <- struct{}{} }()
			go func() { io.Copy(in, out); done <- struct{}{} }()
			<-done
		}()
	}
}

// State возвращает состояние узла, ссылку для входа (если нужна) и имя узла в сети.
func State(node *tsnet.Server) (state, authURL, name string) {
	client, err := node.LocalClient()
	if err != nil {
		return "Error", "", ""
	}
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	status, err := client.StatusWithoutPeers(ctx)
	if err != nil {
		return "Starting", "", ""
	}
	if status.Self != nil {
		// Второй компьютер Tailscale называет obs-pc-1, это имя выбирают в приложении.
		name, _, _ = strings.Cut(status.Self.DNSName, ".")
	}
	return status.BackendState, status.AuthURL, name
}
