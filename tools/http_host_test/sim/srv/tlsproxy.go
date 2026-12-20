// TLS terminator WITHOUT max_fragment_length support (Go crypto/tls ignores
// the extension, like many CDNs): forwards to a plain backend.
package main

import (
	"crypto/tls"
	"io"
	"log"
	"net"
	"os"
)

func main() {
	cert, err := tls.LoadX509KeyPair(os.Args[2], os.Args[3])
	if err != nil { log.Fatal(err) }
	ln, err := tls.Listen("tcp", "127.0.0.1:"+os.Args[1], &tls.Config{Certificates: []tls.Certificate{cert}})
	if err != nil { log.Fatal(err) }
	for {
		c, err := ln.Accept()
		if err != nil { continue }
		go func(c net.Conn) {
			defer c.Close()
			b, err := net.Dial("tcp", "127.0.0.1:"+os.Args[4])
			if err != nil { return }
			defer b.Close()
			go io.Copy(b, c)
			io.Copy(c, b)
		}(c)
	}
}
