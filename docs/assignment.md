# Original assignment

English translation of the specification this project implements (university
group project, Sapienza University of Rome). Notes in *italics* explain how
each requirement is met in the current implementation.

Develop a client-server application that allows a client process to send
encrypted data to a server process. The server must decrypt the data it
receives and save it to a file. Client and server must communicate through
sockets.

## Client specification

The client application receives as input:

- the name of a file (text or binary; a text file is handy to check that the
  program works);
- a key K, 64 bits long (representable as an `unsigned long long int`);
- an integer p, the desired degree of parallelism for the encryption;
- the IP address of the server and the port it is listening on.

The client reads the input file, extracts its content F and determines its
length L. It then splits it into n blocks Bi of 64 bits:

    F = B1 B2 ... Bn

The last block Bn may contain fewer than 64 bits; in that case it must be
filled with padding characters, for example `'\0'`.

For each block Bi the client computes the bitwise XOR with the key K, obtaining
the encrypted block Ci = Bi XOR K.

The ciphertext C is the concatenation of the n blocks, in the order
C1 C2 ... Cn, and must be sent to the server together with the length L of the
original file and the key K. Example of the message structure:
`[C1 C2 ... Cn, L, K]`.

Before terminating, the client waits for an acknowledgement of the message
from the server.

### Client requirements

- The client must use at most p threads to perform the encryption in parallel.
  *Implemented in `block_list_xor()`.*
- The client must correctly handle the server closing the connection.
  *SIGPIPE is ignored; write errors, resets and a missing acknowledgement are
  reported with a clear message and exit status 1.*
- While encrypting and sending, the client must not be interrupted by SIGINT,
  SIGALRM, SIGUSR1, SIGUSR2 or SIGTERM. *These signals are blocked (and
  delivered afterwards) in `encrypt_and_send()`.*

Any data structure shared between threads must be designed to avoid race
conditions. *Each node of the block list is processed by exactly one thread;
the cursor that hands out nodes is protected by a mutex.*

## Server specification

The server application receives as input:

- an integer p, the desired degree of parallelism for the decryption;
- a string s, the prefix of the names of the output files;
- an integer l, the number of connections that can be handled concurrently;
- the port number the server listens on (added later by the professor).

The server listens on a given port and accepts connection requests from
several client processes. It receives from a client a message containing a
ciphertext C, the length L and the 64-bit encryption key K. The server
extracts this information from the message, splits C into n blocks of 64 bits
and, using p threads (p <= n), decrypts the message by computing the bitwise
XOR between K and every block Ci, obtaining Bi = Ci XOR K.

The threads store the decrypted blocks in a shared buffer. Once the message
has been completely decrypted and rebuilt by concatenating the n blocks Bi, it
is saved to a file whose name starts with the prefix s. *Output files are
named `<s>_<pid>_<original file name>`.*

After decrypting the message, but before writing the file, the process sends
the acknowledgement to the client and closes the connection with the client.

### Server requirements

- A server thread that is decrypting a message must not be interrupted by
  SIGINT, SIGALRM, SIGUSR1, SIGUSR2 or SIGTERM.
- A server thread that is writing the decrypted text to disk must not be
  interrupted by SIGINT, SIGALRM, SIGUSR1, SIGUSR2 or SIGTERM. *Both phases run
  with the signals blocked in `handle_connection()`.*
- The shared buffer that stores the decrypted text must be dynamically
  allocated, managed as a linked list of blocks, and race conditions must be
  avoided. *See `block_list.h`.*

## General requirements

- The parameters of the client and the server must be passed on the command
  line or as environment variables. *Both are supported; the command line
  takes precedence.*
- Client and server must correctly handle errors in the input parameters, as
  well as every possible error returned by library functions and system calls.

## Encryption example

    F = "Il mio nome e' legenda"

Binary representation:

    01001001 01101100 00100000 01101101 01101001 01101111
    00100000 01101110 01101111 01101101 01100101 00100000
    01100101 00100111 00100000 01101100 01100101 01100111
    01100101 01101110 01100100 01100001

L = 22 bytes = 176 bits

    K = "emiliano"

Binary representation:

    01100101 01101101 01101001 01101100 01101001 01100001 01101110 01101111

n = 3 blocks; the third one must be padded with 16 bits, all set to 0:

    B1 = 01001001 01101100 00100000 01101101 01101001 01101111 00100000 01101110
    B2 = 01101111 01101101 01100101 00100000 01100101 00100111 00100000 01101100
    B3 = 01100101 01100111 01100101 01101110 01100100 01100001 00000000 00000000

    C1 = B1 XOR K =
         01001001 01101100 00100000 01101101 01101001 01101111 00100000 01101110
     XOR 01100101 01101101 01101001 01101100 01101001 01100001 01101110 01101111
       = 00101100 00000001 01001001 00000001 00000000 00001110 01001110 00000001

*This example is checked by the unit test `test_assignment_example()`.*

## Testing

Design a set of test cases that verify the specification and the requirements
of the client and server processes. *See `tests/` and the Testing section of
the README.*
