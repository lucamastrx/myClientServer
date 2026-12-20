#!/usr/bin/env python3
"""Test helpers that speak the client/server protocol "by hand".

Used by integration_tests.sh to simulate misbehaving peers:

  fake_peer.py server-close PORT_FILE
      Accepts one connection and closes it immediately.

  fake_peer.py server-slow PORT_FILE DELAY RESULT_FILE
      Accepts one connection, waits DELAY seconds, then reads the whole
      request, writes "<L> <received ciphertext bytes>" to RESULT_FILE and
      answers "200".

  fake_peer.py client PORT MODE
      Sends a crafted request to the real server and prints its 3-byte reply
      (or "EOF" if the connection is closed without a reply). MODE is one of:
      bad-name-length, path-traversal, too-large, truncated.
"""
import socket
import struct
import sys
import time

HEADER = struct.Struct(">QQH")  # L, K, name length (big-endian)


def recv_exact(conn, size):
    data = bytearray()
    while len(data) < size:
        chunk = conn.recv(min(size - len(data), 1 << 20))
        if not chunk:
            raise EOFError(f"connection closed after {len(data)} of {size} bytes")
        data += chunk
    return bytes(data)


def listen(port_file):
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", 0))
    srv.listen(1)
    with open(port_file, "w") as f:
        f.write(str(srv.getsockname()[1]))
    return srv


def server_close(port_file):
    srv = listen(port_file)
    conn, _ = srv.accept()
    conn.close()
    srv.close()


def server_slow(port_file, delay, result_file):
    srv = listen(port_file)
    conn, _ = srv.accept()
    time.sleep(float(delay))
    length, _key, name_len = HEADER.unpack(recv_exact(conn, HEADER.size))
    recv_exact(conn, name_len)
    padded = (length + 7) // 8 * 8
    data = recv_exact(conn, padded)
    with open(result_file, "w") as f:
        f.write(f"{length} {len(data)}")
    conn.sendall(b"200")
    conn.close()
    srv.close()


def client(port, mode):
    name = b"file.txt"
    length = 16
    payload = bytes(16)
    if mode == "bad-name-length":
        request = HEADER.pack(length, 1, 0) + payload
    elif mode == "path-traversal":
        name = b"../escape.txt"
        request = HEADER.pack(length, 1, len(name)) + name + payload
    elif mode == "too-large":
        request = HEADER.pack(1 << 40, 1, len(name)) + name
    elif mode == "truncated":
        request = HEADER.pack(1000, 1, len(name)) + name + bytes(100)
    else:
        sys.exit(f"unknown mode {mode}")

    with socket.create_connection(("127.0.0.1", int(port)), timeout=10) as conn:
        conn.sendall(request)
        if mode == "truncated":
            conn.shutdown(socket.SHUT_WR)
        try:
            reply = recv_exact(conn, 3).decode("ascii", "replace")
        except (EOFError, ConnectionResetError):
            reply = "EOF"
    print(reply)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    command, args = sys.argv[1], sys.argv[2:]
    if command == "server-close":
        server_close(*args)
    elif command == "server-slow":
        server_slow(*args)
    elif command == "client":
        client(*args)
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
