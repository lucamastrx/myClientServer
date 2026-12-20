# Design notes

This document explains how the client and the server work internally. For
building and running the programs, see the [README](../README.md).

## Source layout

| File | Responsibility |
|------|----------------|
| `src/client.c` | Command line, file loading, connection, encryption + sending, acknowledgement |
| `src/server.c` | Command line, accept loop, process per connection, decryption, output files |
| `src/block_list.[ch]` | Linked list of 64-bit blocks and the multi-threaded XOR cipher |
| `src/protocol.[ch]` | Wire format: header encoding/decoding, file name validation |
| `src/common.[ch]` | Logging, strict number/key parsing, `read_full`/`write_full`, signal helpers |

The client and the server share every module except their `main` file, so the
cipher, the protocol and the parsing rules cannot drift apart.

## Data flow

```
 CLIENT                                    SERVER (parent)           SERVER (child)
 ──────                                    ───────────────           ──────────────
 parse options / env
 read file into block list
 connect ────────────────────────────────▶ sem_wait (free slot?)
                                           accept ─────────────────▶ fork
 ┌ block SIGINT, SIGALRM, SIGUSR1,                                   receive header + name
 │ SIGUSR2, SIGTERM                                                  validate (400 if bad)
 │ XOR with p threads                                                receive ciphertext
 │ send header | name | ciphertext ─────────────────────────────────▶
 └ restore signal mask                                               ┌ block the same signals
                                                                     │ XOR with p threads
 read 3-byte ACK ◀───────────────────────────────────────────────────│ send "200", close socket
 exit 0 if "200"                                                     │ write PREFIX_PID_NAME
                                                                     └ restore mask, exit
                                           SIGCHLD handler:
                                           waitpid + sem_post
```

## Wire protocol

All integers are unsigned and big-endian (network byte order), so a client and
a server running on machines with different endianness interoperate.

| Offset | Size | Field |
|--------|------|-------|
| 0 | 8 | `L` — length of the original file in bytes (max 1 GiB) |
| 8 | 8 | `K` — 64-bit key |
| 16 | 2 | `N` — length of the file name (1–255) |
| 18 | `N` | file name, without path and without a terminating NUL |
| 18 + `N` | `8 × ⌈L / 8⌉` | ciphertext `C1 … Cn`, last block zero-padded before encryption |

The server answers with a 3-byte ASCII status:

| Code | Meaning |
|------|---------|
| `200` | Message received and decrypted (sent before the file is written, as the assignment requires) |
| `400` | Invalid request: empty/too long/unsafe file name, or file larger than 1 GiB |
| `500` | The server could not allocate memory or decrypt the message |

The assignment describes the message as `[C1 C2 … Cn, L, K]`; the header is
sent *first* so that the server knows how many bytes to expect and can reject a
bad request before receiving the payload.

## The cipher

The text is split into `n = ⌈L / 8⌉` blocks of 64 bits and every block is
XORed with the key: `Ci = Bi XOR K`, `Bi = Ci XOR K`.

The key is applied **byte by byte in big-endian order**: the most significant
byte of `K` is XORed with the first byte of each block. With the key
`"emiliano"` the first byte of the file is XORed with `'e'`, exactly as in the
worked example of the assignment, on any CPU. (Interpreting the block as a
native `uint64_t` and XORing it with `K` directly — what the first version of
the project did — reverses the key bytes on little-endian machines.)

A key can be given as:

- a decimal number made only of digits, from `0` to `18446744073709551615`;
- any other text of 1 to 8 characters, packed with the first character in the
  most significant byte (`"abc"` → `0x616263`).

## The block list

The assignment asks for the decrypted text to be stored in a dynamically
allocated buffer *managed as a linked list of blocks*. `block_list_t` is a
singly linked list of nodes; each node owns a contiguous array of up to 8192
blocks (64 KiB) allocated with `calloc`, which also provides the zero padding
of the last block.

The node size is `min(⌈n / p⌉, 8192)` blocks: small files are split into at
least `p` nodes (so every thread gets work), large files into 64 KiB chunks.
Using chunks instead of one node per 8-byte block keeps the memory overhead
negligible and the inner loop cache- and vectorisation-friendly.

The client reads the file straight into the list and sends it node by node;
the server receives the ciphertext straight into the list and writes the file
node by node. No intermediate copy of the whole message is made.

## Multi-threading

`block_list_xor()` starts `min(p, number of nodes)` threads. They share a
`xor_job_t`:

```c
typedef struct {
    pthread_mutex_t lock; /* protects `next` */
    block_node_t *next;   /* next node to process */
    uint64_t key_pattern;
} xor_job_t;
```

Each thread repeatedly takes the next node under the mutex and then XORs it
*without* holding the lock. Every node is therefore processed by exactly one
thread (no data races — verified with ThreadSanitizer in CI), and threads that
finish early simply take more nodes (dynamic load balancing). Contiguous chunks
also avoid the false sharing caused by interleaving 8-byte blocks between
threads.

If a thread cannot be created, the threads already running still process every
node; the function fails only if no thread at all can be started.

## Processes and the connection limit

The server handles each connection in a child process created with `fork()`.
The parent:

1. waits on an unnamed POSIX semaphore initialised to `L` (`-l`): when `L`
   children are active it stops accepting, and new clients wait in the
   kernel's listen backlog;
2. accepts a connection and forks;
3. closes its copy of the connection socket and loops.

A `SIGCHLD` handler (installed with `SA_RESTART | SA_NOCLDSTOP`) reaps every
terminated child with `waitpid(-1, …, WNOHANG)` in a loop — signals can merge —
and calls `sem_post()` (async-signal-safe) for each one, freeing a slot. The
handler preserves `errno`.

Each child sets a 30-second receive timeout, so a client that connects and
then stays silent cannot occupy a slot forever.

## Signals

| Phase | Signals SIGINT, SIGALRM, SIGUSR1, SIGUSR2, SIGTERM |
|-------|----------------------------------------------------|
| Client: encryption and sending | blocked with `pthread_sigmask` |
| Server child: decryption, ACK, file writing | blocked with `pthread_sigmask` |
| Everything else | default disposition |

Blocking (instead of ignoring) means a signal received during a critical
section is not lost: it stays pending and takes effect as soon as the section
ends. Worker threads are created while the mask is in place, so they inherit
it. The integration tests check this by sending `SIGTERM` to a client in the
middle of a 64 MiB transfer and verifying that the server still receives every
byte.

`SIGPIPE` is ignored in both programs: writing to a connection closed by the
peer returns `EPIPE`, which is reported as an error, instead of silently
killing the process.

## Output files

Files are written as `<prefix>_<pid>_<name>`. The prefix may contain a
directory (`-s received/out`), which must exist when the server starts. If the
file already exists, ` (1)`, ` (2)`, … is inserted before the extension. Files
are created with `O_CREAT | O_EXCL`, so two processes can never pick the same
name and an existing file is never overwritten.

The file name sent by the client is validated: it must be 1–255 bytes long,
must not contain `/` or control characters and must not be `.` or `..`, so a
malicious client cannot write outside the output directory.

## Error handling

- Every system call and library function that can fail is checked.
- `read_full()` / `write_full()` loop until all bytes are transferred,
  retrying on `EINTR`; TCP delivers data in arbitrary chunks, so a single
  `read()` is never assumed to return a whole message.
- Numbers on the command line are parsed strictly (`3abc`, `-1`, `0` for a
  count, out-of-range values are rejected).
- A failure in a child process never stops the server.

## Known limitations

- **Not real cryptography.** A repeated 64-bit XOR key is trivially broken,
  and the key travels in clear next to the ciphertext — both are requirements
  of the assignment.
- Files are kept in memory; the maximum size is 1 GiB (`PROTO_MAX_FILE_SIZE`).
- Because the acknowledgement is sent *before* the file is written (as the
  assignment requires), an error while writing is reported only in the server
  log.
- The server listens on IPv4 only (the client resolves both IPv4 and IPv6).
- Linux only: unnamed POSIX semaphores (`sem_init`) are not available on macOS.
