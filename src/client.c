/**
 * @file client.c
 * @brief Client: encrypts a file with a 64-bit XOR key using up to p threads
 *        and sends it to the server over TCP, then waits for the
 *        acknowledgement.
 *
 * Usage: client -f FILE -k KEY -p THREADS -a ADDRESS -t PORT
 */
#include "block_list.h"
#include "common.h"
#include "protocol.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <inttypes.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

/** Runtime configuration of the client. */
typedef struct {
    const char *input_file; /**< Path of the file to send. */
    uint64_t key;           /**< 64-bit XOR key. */
    unsigned threads;       /**< Maximum number of encryption threads (p). */
    const char *address;    /**< Server IP address or host name. */
    const char *port;       /**< Server TCP port (validated, kept as text). */
} client_config_t;

/* ------------------------------------------------------------------------ */
/* Command line                                                              */
/* ------------------------------------------------------------------------ */

static void print_usage(FILE *stream, const char *program)
{
    fprintf(stream,
            "Usage: %s -f FILE -k KEY -p THREADS -a ADDRESS -t PORT\n"
            "\n"
            "Encrypts FILE with a 64-bit XOR key using up to THREADS threads and sends it\n"
            "to the server listening on ADDRESS:PORT.\n"
            "\n"
            "Options (environment variable in brackets):\n"
            "  -f, --file FILE      file to send                       [MCS_INPUT_FILE]\n"
            "  -k, --key KEY        64-bit key: a decimal number or a  [MCS_KEY]\n"
            "                       text of up to 8 characters\n"
            "  -p, --threads N      encryption threads (1-%d)        [MCS_THREADS]\n"
            "  -a, --address HOST   server IP address or host name     [MCS_SERVER_ADDR]\n"
            "  -t, --port PORT      server TCP port (1-65535)          [MCS_PORT]\n"
            "  -h, --help           show this help and exit\n"
            "\n"
            "Command-line options take precedence over environment variables.\n",
            program, MCS_MAX_THREADS);
}

/**
 * @brief Reads the configuration from the environment and the command line.
 * @return 0 on success, 1 if the help was printed, -1 on invalid input.
 */
static int parse_arguments(int argc, char *argv[], client_config_t *cfg)
{
    const char *file = getenv("MCS_INPUT_FILE");
    const char *key = getenv("MCS_KEY");
    const char *threads = getenv("MCS_THREADS");
    const char *address = getenv("MCS_SERVER_ADDR");
    const char *port = getenv("MCS_PORT");

    static const struct option long_options[] = {
        {"file", required_argument, NULL, 'f'},
        {"key", required_argument, NULL, 'k'},
        {"threads", required_argument, NULL, 'p'},
        {"address", required_argument, NULL, 'a'},
        {"port", required_argument, NULL, 't'},
        {"help", no_argument, NULL, 'h'},
        {NULL, 0, NULL, 0},
    };

    int opt;
    while ((opt = getopt_long(argc, argv, "f:k:p:a:t:h", long_options, NULL)) != -1) {
        switch (opt) {
        case 'f':
            file = optarg;
            break;
        case 'k':
            key = optarg;
            break;
        case 'p':
            threads = optarg;
            break;
        case 'a':
            address = optarg;
            break;
        case 't':
            port = optarg;
            break;
        case 'h':
            print_usage(stdout, argv[0]);
            return 1;
        default:
            fprintf(stderr, "Try '%s --help' for more information.\n", argv[0]);
            return -1;
        }
    }
    if (optind < argc) {
        log_error("unexpected argument '%s'", argv[optind]);
        fprintf(stderr, "Try '%s --help' for more information.\n", argv[0]);
        return -1;
    }

    if (file == NULL || key == NULL || threads == NULL || address == NULL || port == NULL) {
        const required_option_t required[] = {
            {file, "-f/--file"},       {key, "-k/--key"},   {threads, "-p/--threads"},
            {address, "-a/--address"}, {port, "-t/--port"},
        };
        report_missing_options(required, sizeof(required) / sizeof(required[0]));
        fprintf(stderr, "Try '%s --help' for more information.\n", argv[0]);
        return -1;
    }

    const char *key_error = parse_key(key, &cfg->key);
    if (key_error != NULL) {
        log_error("invalid key: %s", key_error);
        return -1;
    }

    unsigned long value;
    if (!parse_uint(threads, 1, MCS_MAX_THREADS, &value)) {
        log_error("invalid number of threads '%s' (expected an integer between 1 and %d)", threads,
                  MCS_MAX_THREADS);
        return -1;
    }
    cfg->threads = (unsigned)value;

    if (!parse_uint(port, 1, 65535, &value)) {
        log_error("invalid port '%s' (expected an integer between 1 and 65535)", port);
        return -1;
    }
    cfg->port = port;

    if (address[0] == '\0') {
        log_error("the server address must not be empty");
        return -1;
    }
    cfg->address = address;
    cfg->input_file = file;
    return 0;
}

/* ------------------------------------------------------------------------ */
/* Steps of the transfer                                                     */
/* ------------------------------------------------------------------------ */

/** Reads the whole input file into a zero-padded list of 64-bit blocks. */
static int load_file(const char *path, unsigned threads, block_list_t *message)
{
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        log_error_code(errno, "cannot open '%s'", path);
        return -1;
    }

    struct stat st;
    if (fstat(fd, &st) != 0) {
        log_error_code(errno, "cannot stat '%s'", path);
        close(fd);
        return -1;
    }
    if (!S_ISREG(st.st_mode)) {
        log_error("'%s' is not a regular file", path);
        close(fd);
        return -1;
    }
    if ((uint64_t)st.st_size > PROTO_MAX_FILE_SIZE) {
        log_error("'%s' is too large (%" PRIu64 " bytes, the maximum is %" PRIu64 ")", path,
                  (uint64_t)st.st_size, PROTO_MAX_FILE_SIZE);
        close(fd);
        return -1;
    }

    if (block_list_create(message, (uint64_t)st.st_size, threads) != 0) {
        log_error_code(errno, "cannot allocate memory for '%s'", path);
        close(fd);
        return -1;
    }

    const io_status_t status = block_list_read(message, fd, false);
    const int saved_errno = errno;
    close(fd);
    if (status != IO_OK) {
        if (status == IO_EOF) {
            log_error("'%s' was truncated while it was being read", path);
        } else {
            log_error_code(saved_errno, "cannot read '%s'", path);
        }
        block_list_destroy(message);
        return -1;
    }
    return 0;
}

/** Connects to the server, trying every address returned by the resolver. */
static int connect_to_server(const char *address, const char *port)
{
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_NUMERICSERV;

    struct addrinfo *results = NULL;
    const int gai_status = getaddrinfo(address, port, &hints, &results);
    if (gai_status != 0) {
        log_error("cannot resolve '%s': %s", address, gai_strerror(gai_status));
        return -1;
    }

    int sock = -1;
    int last_errno = 0;
    for (const struct addrinfo *ai = results; ai != NULL; ai = ai->ai_next) {
        sock = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (sock < 0) {
            last_errno = errno;
            continue;
        }
        if (connect(sock, ai->ai_addr, ai->ai_addrlen) == 0) {
            break;
        }
        last_errno = errno;
        close(sock);
        sock = -1;
    }
    freeaddrinfo(results);

    if (sock < 0) {
        log_error_code(last_errno, "cannot connect to %s port %s", address, port);
        return -1;
    }
    log_info("connected to %s port %s", address, port);
    return sock;
}

static void report_send_error(int err)
{
    if (err == EPIPE || err == ECONNRESET) {
        log_error("the server closed the connection while data was being sent");
    } else {
        log_error_code(err, "cannot send data to the server");
    }
}

/**
 * Encrypts the message and sends header, file name and ciphertext.
 * SIGINT, SIGALRM, SIGUSR1, SIGUSR2 and SIGTERM are blocked meanwhile, as
 * required by the assignment; they are delivered once sending is complete.
 */
static int encrypt_and_send(int sock, const client_config_t *cfg, const char *file_name,
                            block_list_t *message)
{
    sigset_t old_mask;
    if (block_critical_signals(&old_mask) != 0) {
        log_error_code(errno, "cannot block signals");
        return -1;
    }

    int result = -1;
    unsigned threads_used = 0;
    if (block_list_xor(message, cfg->key, cfg->threads, &threads_used) != 0) {
        log_error_code(errno, "encryption failed");
        goto out;
    }
    if (message->nblocks == 0) {
        log_info("the file is empty: nothing to encrypt");
    } else {
        log_ok("encrypted %zu block(s) of 64 bits using %u thread(s)", message->nblocks,
               threads_used);
    }

    /* Header and file name are sent together to avoid a tiny extra packet. */
    const size_t name_len = strlen(file_name);
    const proto_header_t header = {
        .length = message->length,
        .key = cfg->key,
        .name_len = (uint16_t)name_len,
    };
    uint8_t request[PROTO_HEADER_SIZE + PROTO_MAX_FILENAME];
    proto_encode_header(&header, request);
    /* The file name travels without a terminating NUL: its length is in the header. */
    memcpy(request + PROTO_HEADER_SIZE, file_name, name_len);

    if (write_full(sock, request, PROTO_HEADER_SIZE + name_len) != IO_OK ||
        block_list_write(message, sock, true) != IO_OK) {
        report_send_error(errno);
        goto out;
    }
    log_ok("sent '%s': %" PRIu64 " byte(s) of plaintext, %" PRIu64 " byte(s) of ciphertext",
           file_name, message->length, block_list_padded_size(message));
    result = 0;

out:
    if (restore_signal_mask(&old_mask) != 0) {
        log_error_code(errno, "cannot restore the signal mask");
        result = -1;
    }
    return result;
}

/** Waits for the 3-byte acknowledgement and checks it. */
static int wait_for_ack(int sock)
{
    char ack[PROTO_ACK_SIZE + 1] = {0};
    const io_status_t status = read_full(sock, ack, PROTO_ACK_SIZE);
    if (status == IO_EOF) {
        log_error("the server closed the connection without sending an acknowledgement");
        return -1;
    }
    if (status == IO_ERROR) {
        if (errno == ECONNRESET) {
            log_error("the connection was reset by the server before the acknowledgement");
        } else {
            log_error_code(errno, "cannot receive the acknowledgement");
        }
        return -1;
    }

    if (strcmp(ack, ACK_OK) == 0) {
        log_ok("transfer acknowledged by the server (%s)", ack);
        return 0;
    }
    if (strcmp(ack, ACK_BAD_REQUEST) == 0) {
        log_error("the server rejected the request (%s bad request)", ack);
    } else if (strcmp(ack, ACK_SERVER_ERROR) == 0) {
        log_error("the server could not process the file (%s server error)", ack);
    } else {
        for (size_t i = 0; i < PROTO_ACK_SIZE; i++) {
            if (!isprint((unsigned char)ack[i])) {
                ack[i] = '?';
            }
        }
        log_error("unexpected acknowledgement from the server: '%s'", ack);
    }
    return -1;
}

/* ------------------------------------------------------------------------ */
/* Entry point                                                               */
/* ------------------------------------------------------------------------ */

int main(int argc, char *argv[])
{
    log_init("client");

    client_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    const int parsed = parse_arguments(argc, argv, &cfg);
    if (parsed != 0) {
        return parsed > 0 ? EXIT_SUCCESS : EXIT_FAILURE;
    }

    /* Without this, writing to a socket closed by the server would kill the
     * process with SIGPIPE instead of returning an error. */
    if (ignore_sigpipe() != 0) {
        log_error_code(errno, "cannot ignore SIGPIPE");
        return EXIT_FAILURE;
    }

    const char *file_name = path_basename(cfg.input_file);
    if (!proto_filename_is_valid(file_name, strlen(file_name))) {
        log_error("invalid file name '%s' (1-%d characters, no control characters)", file_name,
                  PROTO_MAX_FILENAME);
        return EXIT_FAILURE;
    }
    if (cfg.key == 0) {
        log_warn("the key is 0: the file will be sent unencrypted");
    }

    block_list_t message;
    if (load_file(cfg.input_file, cfg.threads, &message) != 0) {
        return EXIT_FAILURE;
    }
    log_info("read '%s': %" PRIu64 " byte(s), %zu block(s) of 64 bits", cfg.input_file,
             message.length, message.nblocks);

    const int sock = connect_to_server(cfg.address, cfg.port);
    if (sock < 0) {
        block_list_destroy(&message);
        return EXIT_FAILURE;
    }

    int status = encrypt_and_send(sock, &cfg, file_name, &message);
    block_list_destroy(&message);
    if (status == 0) {
        status = wait_for_ack(sock);
    }
    close(sock);
    return status == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
