// twitch-link: помощник плагина. Делает WebSocket-сервер OBS доступным в вашей сети Tailscale.
// Запускается плагином и завершается вместе с OBS (когда закрывается stdin).
package main

import (
	"context"
	"flag"
	"fmt"
	"io"
	"net"
	"os"
	"time"

	"obslink/proxy"
)

func main() {
	dir := flag.String("dir", "", "папка для ключей узла")
	target := flag.String("target", "127.0.0.1:4455", "адрес WebSocket-сервера OBS")
	flag.Parse()
	if *dir == "" {
		os.Exit(2)
	}
	node := proxy.NewNode(*dir, proxy.PCName)
	defer node.Close()
	listener, err := node.Listen("tcp", ":4455")
	if err != nil {
		fmt.Println("Error|")
		os.Exit(1)
	}
	var dialer net.Dialer
	go proxy.Serve(listener, func(ctx context.Context) (net.Conn, error) {
		return dialer.DialContext(ctx, "tcp", *target)
	})
	go func() {
		for {
			state, url, name := proxy.State(node)
			fmt.Printf("%s|%s|%s\n", state, url, name) // читает плагин
			time.Sleep(2 * time.Second)
		}
	}()
	io.Copy(io.Discard, os.Stdin)
}
