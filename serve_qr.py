#!/usr/bin/env python3
"""
Serve a .cia on your local network and show a QR code for FBI.

  python3 tools/serve_qr.py LifeTracker3DS.cia [port]

On the 3DS: FBI -> Remote Install -> Scan QR Code, point the camera at the code.
Your PC and 3DS must be on the same Wi-Fi. Press Ctrl+C here when the install finishes.
Needs:  pip install "qrcode[pil]"
"""
import http.server
import os
import socket
import socketserver
import sys
import urllib.parse


def lan_ip():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(("10.255.255.255", 1))   # no packet is sent; just picks the LAN interface
        return s.getsockname()[0]
    except OSError:
        return "127.0.0.1"
    finally:
        s.close()


def main():
    if len(sys.argv) < 2 or not os.path.isfile(sys.argv[1]):
        sys.exit("usage: serve_qr.py <file.cia> [port]  (build it first with: make cia)")
    cia = os.path.abspath(sys.argv[1])
    port = int(sys.argv[2]) if len(sys.argv) > 2 else 8080
    url = f"http://{lan_ip()}:{port}/{urllib.parse.quote(os.path.basename(cia))}"

    try:
        import qrcode
    except ImportError:
        sys.exit('Missing package: run  pip install "qrcode[pil]"  and try again.\nURL would be: ' + url)

    qr = qrcode.QRCode(border=2)
    qr.add_data(url)
    qr.make(fit=True)
    qr.print_ascii(invert=True)
    png = os.path.join(os.getcwd(), "fbi_qr.png")
    try:
        qr.make_image(fill_color="black", back_color="white").save(png)
        print(f"QR image saved to {png} (open it if the terminal code won't scan)")
    except Exception:
        pass

    print(f"\nServing {url}\nFBI -> Remote Install -> Scan QR Code. Ctrl+C to stop.\n")
    os.chdir(os.path.dirname(cia))
    socketserver.TCPServer.allow_reuse_address = True
    with socketserver.TCPServer(("", port), http.server.SimpleHTTPRequestHandler) as httpd:
        try:
            httpd.serve_forever()
        except KeyboardInterrupt:
            print("stopped")


if __name__ == "__main__":
    main()
