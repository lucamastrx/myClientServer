# parallel-xor-client-server

[![CI](https://github.com/lucamastrx/parallel-xor-client-server/actions/workflows/ci.yml/badge.svg)](https://github.com/lucamastrx/parallel-xor-client-server/actions/workflows/ci.yml)
![Language: C11](https://img.shields.io/badge/language-C11-blue)
![Platform: Linux](https://img.shields.io/badge/platform-Linux-lightgrey)
[![License: MIT](https://img.shields.io/badge/license-MIT-green)](LICENSE)

A concurrent TCP client/server written in C with POSIX APIs. The **client**
splits a file into 64-bit blocks, encrypts them with a XOR key using a pool of
threads and sends them over a socket; the **server** handles every connection
in its own process, decrypts the data in parallel and saves it to disk.

> Originally a university group project (Sapienza University of Rome). The XOR
> "cipher" is the one required by the assignment and is **not** secure
> cryptography: the point of the project is systems programming — sockets,
> processes, threads, synchronisation and signals.

## Highlights

- **Process-per-connection server** (`fork`) with a POSIX semaphore that caps
  the number of connections handled at the same time; a `SIGCHLD` handler
  reaps children so no zombies are left behind.
- **Parallel encryption/decryption** with up to `p` pthreads working on a
  dynamically allocated linked list of blocks; work is handed out through a
  mutex-protected cursor, so there are no data races.
- **Signal-safe critical sections**: `SIGINT`, `SIGALRM`, `SIGUSR1`,
  `SIGUSR2` and `SIGTERM` are blocked (not lost) while encrypting/sending and
  while decrypting/writing.
- **Robust networking**: a documented, endian-independent binary protocol;
  full read/write loops; validation of every field; receive timeouts; file
  names that cannot escape the output directory; `SIGPIPE` handled.
- **Tested**: unit tests and 50 integration tests, run in GitHub Actions with
  gcc, clang, AddressSanitizer + UndefinedBehaviorSanitizer and
  ThreadSanitizer.

## Quick start

Requirements: Linux, a C11 compiler (gcc or clang) and `make`. The tests also
need `bash` and `python3`.

```sh
make                                   # builds bin/server and bin/client

mkdir -p received
./bin/server -p 4 -s received/out -l 2 -t 9000 &

./bin/client -f tests/data/sonnet.txt -k emiliano -p 4 -a 127.0.0.1 -t 9000
```

```text
[client] read 'tests/data/sonnet.txt': 5179 byte(s), 648 block(s) of 64 bits
[client] connected to 127.0.0.1 port 9000
[client] encrypted 648 block(s) of 64 bits using 4 thread(s)
[client] sent 'sonnet.txt': 5179 byte(s) of plaintext, 5184 byte(s) of ciphertext
[client] transfer acknowledged by the server (200)

[server] listening on port 9000 (threads: 4, max connections: 2, output prefix: 'received/out')
[server] connection from 127.0.0.1:49716 handled by process 8539
[server 8539] receiving 'sonnet.txt' from 127.0.0.1:49716: 5179 byte(s)
[server 8539] decrypted 648 block(s) of 64 bits using 4 thread(s)
[server 8539] saved 'received/out_8539_sonnet.txt' (5179 byte(s))
```

The received file is identical to the original:
`cmp tests/data/sonnet.txt received/out_*_sonnet.txt`.

## Usage

Every option can also be set through an environment variable; options on the
command line take precedence. Run either program with `--help` for a summary.

### Server

```sh
./bin/server -p THREADS -s PREFIX -l MAX_CONNECTIONS -t PORT
```

| Option | Environment | Description |
|--------|-------------|-------------|
| `-p`, `--threads` | `MCS_THREADS` | Threads used to decrypt each file (1–1024) |
| `-s`, `--prefix` | `MCS_PREFIX` | Prefix of the output files; may include an existing directory, e.g. `received/out` |
| `-l`, `--max-connections` | `MCS_MAX_CONN` | Connections handled at the same time (1–1024); other clients wait |
| `-t`, `--port` | `MCS_PORT` | TCP port to listen on (1–65535) |

Received files are saved as `<prefix>_<pid>_<original name>`; an existing
file is never overwritten (` (1)`, ` (2)`, … is added instead).

### Client

```sh
./bin/client -f FILE -k KEY -p THREADS -a ADDRESS -t PORT
```

| Option | Environment | Description |
|--------|-------------|-------------|
| `-f`, `--file` | `MCS_INPUT_FILE` | File to send (text or binary, up to 1 GiB) |
| `-k`, `--key` | `MCS_KEY` | 64-bit key: a decimal number (`12345`) or a text of up to 8 characters (`emiliano`) |
| `-p`, `--threads` | `MCS_THREADS` | Threads used to encrypt the file (1–1024) |
| `-a`, `--address` | `MCS_SERVER_ADDR` | Server IP address or host name |
| `-t`, `--port` | `MCS_PORT` | Server TCP port |

The client exits with status 0 only if the server acknowledges the transfer.

```sh
# Same transfer, configured through the environment
MCS_INPUT_FILE=notes.txt MCS_KEY=secret MCS_THREADS=2 \
MCS_SERVER_ADDR=localhost MCS_PORT=9000 ./bin/client
```

## How it works

```
 CLIENT                                   SERVER (parent)          SERVER (child process)
 read file → linked list of blocks
 connect ───────────────────────────────▶ wait for a free slot
                                          accept, fork ──────────▶ receive header + file name
 [signals blocked]                                                 receive ciphertext
 XOR with p threads                                                [signals blocked]
 send header | name | ciphertext ────────────────────────────────▶ XOR with p threads
 wait for ACK ◀────────────────────────────────────────────────── send "200", close
 exit 0                                                            write PREFIX_PID_NAME
                                          SIGCHLD → waitpid,
                                          free the slot
```

Request format (big-endian):

| Field | Size |
|-------|------|
| `L` — original file length | 8 bytes |
| `K` — key | 8 bytes |
| `N` — file name length | 2 bytes |
| file name | `N` bytes |
| ciphertext `C1 … Cn` (last block zero-padded) | `8 × ⌈L / 8⌉` bytes |

The server replies with `200` (OK), `400` (invalid request) or `500` (server
error). Design decisions, the threading model and the signal handling are
described in [docs/design.md](docs/design.md); the original assignment is in
[docs/assignment.md](docs/assignment.md).

## Project structure

```
.
├── src/
│   ├── client.c          # client entry point
│   ├── server.c          # server entry point (accept loop, fork, semaphore)
│   ├── block_list.c/.h   # linked list of 64-bit blocks + parallel XOR
│   ├── protocol.c/.h     # wire format and validation
│   └── common.c/.h       # logging, parsing, robust I/O, signal helpers
├── tests/
│   ├── unit_tests.c          # unit tests (parsing, cipher, protocol, naming)
│   ├── integration_tests.sh  # end-to-end tests with real processes
│   ├── fake_peer.py          # misbehaving client/server used by the tests
│   └── data/                 # sample input files
├── docs/
│   ├── design.md
│   └── assignment.md
├── .github/workflows/ci.yml
└── Makefile
```

## Testing

```sh
make test                                          # unit + integration tests
make clean && make SANITIZE=address,undefined test # with ASan + UBSan
make clean && make SANITIZE=thread test            # with ThreadSanitizer
```

The integration tests start real servers and clients on random local ports
and cover:

- round trips of empty, tiny, block-aligned, text and binary files up to
  20 MiB, with different keys and thread counts, verified byte by byte;
- configuration through environment variables and precedence of the command
  line;
- 10 simultaneous clients, and the connection limit (`-l 1`): a second client
  waits until the slot is released;
- malformed requests (empty or path-traversal file names, oversized or
  truncated payloads), a server that closes the connection, no server running,
  existing output files;
- a `SIGTERM` sent to the client in the middle of a 64 MiB transfer, which is
  deferred until all the data has been sent;
- invalid arguments for both programs.

The unit tests also check the worked example of the assignment
(`"Il mio nome e' legenda"` XOR `"emiliano"` → `2C 01 49 01 00 0E 4E 01`).

## Limitations

- XOR with a repeated 64-bit key provides no real confidentiality, and the key
  is sent together with the ciphertext — both required by the assignment.
- Files are kept in memory, so the maximum size is 1 GiB.
- The acknowledgement is sent before the file is written (assignment
  requirement): a write error is visible only in the server log.
- Linux only; the server listens on IPv4.

## Authors
Developed as a group project for the Operating Systems course at Sapienza University of Rome (2025).

Group project by:

- **Luca Mastrantonio** ([@lucamastrx](https://github.com/lucamastrx)) — 
  networking: sockets, client/server communication, acknowledgements and the
  `fork`-based server
- **Chiara Viberti** ([@ChiaraVib](https://github.com/ChiaraVib)) — multi-threaded encryption and decryption
- **Alain Niccolò Manieri** ([@manieri-1764571](https://github.com/manieri-1764571)) — command-line and environment-variable
  configuration

Signal handling and integration were done together. The code was later
reorganised and hardened (new protocol, shared modules, tests and CI).

## License

Released under the [MIT License](LICENSE).
