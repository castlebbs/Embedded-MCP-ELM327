import socket

def start_syslog_server(host="0.0.0.0", port=514):
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind((host, port))
    print(f"Syslog server listening on {host}:{port}")

    while True:
        data, addr = sock.recvfrom(4096)
        message = data.decode(errors="ignore").strip()
        print(f"{addr[0]}: {message}")

if __name__ == "__main__":
    start_syslog_server()

