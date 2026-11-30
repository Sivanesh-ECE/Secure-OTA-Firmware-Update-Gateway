#!/usr/bin/env python3
"""
Secure OTA Firmware Server
Hosts ESP32 application binaries and signed manifests over HTTP for SiWx917 gateway.
"""
import os
import sys
import json
import socket
import argparse
from http.server import HTTPServer, BaseHTTPRequestHandler

SERVER_DIR = os.path.dirname(os.path.abspath(__file__))
FIRMWARE_DIR = os.path.join(SERVER_DIR, "firmware")

class OTAServerHandler(BaseHTTPRequestHandler):
    server_version = "SecureOTAGatewayServer/1.0"

    def log_message(self, format, *args):
        client_ip = self.client_address[0]
        print(f"[{self.log_date_time_string()}] {client_ip} -> {format % args}")

    def do_GET(self):
        url_path = self.path.split('?')[0].strip()
        print(f"[HTTP GET] Request URI: {url_path} from {self.client_address[0]}")

        # Normalize paths
        if url_path in ["/", "/manifest", "/manifest.json"]:
            target_file = os.path.join(FIRMWARE_DIR, "manifest.json")
            content_type = "application/json"
        elif url_path in ["/manifest.sig"]:
            target_file = os.path.join(FIRMWARE_DIR, "manifest.sig")
            content_type = "application/octet-stream"
        elif url_path.startswith("/firmware/"):
            filename = os.path.basename(url_path)
            target_file = os.path.join(FIRMWARE_DIR, filename)
            content_type = "application/octet-stream"
        elif url_path in ["/esp32_app.bin", "/firmware.bin"]:
            target_file = os.path.join(FIRMWARE_DIR, "esp32_app.bin")
            content_type = "application/octet-stream"
        else:
            self.send_error(404, f"File Not Found: {url_path}")
            return

        if not os.path.exists(target_file):
            print(f"[HTTP 404] File does not exist on server: {target_file}")
            self.send_error(404, f"File Not Found: {target_file}")
            return

        try:
            file_size = os.path.getsize(target_file)
            self.send_response(200)
            self.send_header("Content-Type", content_type)
            self.send_header("Content-Length", str(file_size))
            self.send_header("Connection", "close")
            self.send_header("Access-Control-Allow-Origin", "*")
            self.end_headers()

            with open(target_file, "rb") as f:
                bytes_sent = 0
                while True:
                    chunk = f.read(8192)
                    if not chunk:
                        break
                    self.wfile.write(chunk)
                    bytes_sent += len(chunk)

            print(f"[HTTP 200] Successfully sent {bytes_sent} bytes of {os.path.basename(target_file)}")

        except Exception as e:
            print(f"[HTTP 500] Error reading/sending file: {e}")

def get_lan_ip():
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.connect(("8.8.8.8", 80))
        ip = s.getsockname()[0]
        s.close()
        return ip
    except Exception:
        return "127.0.0.1"

def main():
    parser = argparse.ArgumentParser(description="Secure OTA Firmware Distribution Server")
    parser.add_argument("--host", default="0.0.0.0", help="Host interface (default: 0.0.0.0)")
    parser.add_argument("--port", type=int, default=8080, help="Server port (default: 8080)")
    args = parser.parse_args()

    os.makedirs(FIRMWARE_DIR, exist_ok=True)
    lan_ip = get_lan_ip()

    print("==================================================")
    print("        Secure OTA Firmware Server v1.0          ")
    print("==================================================")
    print(f" Listening on Interface: {args.host}")
    print(f" Server Port:           {args.port}")
    print(f" Laptop LAN IP Address:  {lan_ip}")
    print(f" Manifest URL:          http://{lan_ip}:{args.port}/manifest.json")
    print(f" Firmware URL:          http://{lan_ip}:{args.port}/firmware/esp32_app.bin")
    print("==================================================")

    server = HTTPServer((args.host, args.port), OTAServerHandler)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nShutting down server...")
        server.server_close()

if __name__ == "__main__":
    main()
