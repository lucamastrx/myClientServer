/**
 * @file server.c
 * @brief Server: accepts encrypted files from clients, decrypts them with up
 *        to p threads and saves them to disk.
 *
 * Every connection is handled by a child process (fork). A semaphore limits
 * the number of connections handled at the same time to L; further clients
 * wait in the listen backlog until a slot becomes free.
 *
 * Usage: server -p THREADS -s PREFIX -l MAX_CONNECTIONS -t PORT
 */
#include "block_list.h"
#include "common.h"
#include "protocol.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <inttypes.h>
#include <netinet/in.h>
#include <semaphore.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

/** Upper bound for the number of concurrent connections (-l). */
#define MAX_CONNECTIONS 1024

/** A client that stays silent for this many seconds is disconnected. */
#define RECEIVE_TIMEOUT_SECONDS 30

/** How many " (n)" variants are tried when the output file already exists. */
#define MAX_NAME_ATTEMPTS 999

/** Maximum length of a file name on common Linux file systems. */
#define OUTPUT_NAME_MAX 255

/** Runtime configuration of the server. */
typedef struct {
    unsigned threads;         /**< Maximum number of decryption threads (p). */
    const char *prefix;       /**< Prefix of the output files (s). */
    unsigned max_connections; /**< Connections handled concurrently (l). */
    uint16_t port;            /**< TCP port to listen on. */
} server_config_t;

/** Number of connections that can still be accepted. Posted by the SIGCHLD
 *  handler every time a child process terminates. */
static sem_t g_free_slots;

/* ------------------------------------------------------------------------ */
/* Command line                                                              */
/* ------------------------------------------------------------------------ */

static void print_usage(FILE *stream, const char *program)
{
    fprintf(stream,
            "Usage: %s -p THREADS -s PREFIX -l MAX_CONNECTIONS -t PORT\n"
            "\n"
            "Receives encrypted files, decrypts them using up to THREADS threads and saves\n"
            "them as PREFIX_<pid>_<original name>.\n"
            "\n"
            "Options (environment variable in brackets):\n"
            "  -p, --threads N           decryption threads (1-%d)        [MCS_THREADS]\n"
            "  -s, --prefix PREFIX       prefix of the output files, may    [MCS_PREFIX]\n"
            "                            include a directory (out/recv)\n"
            "  -l, --max-connections N   connections handled at the same    [MCS_MAX_CONN]\n"
            "                            time (1-%d)\n"
            "  -t, --port PORT           TCP port to listen on (1-65535)    [MCS_PORT]\n"
            "  -h, --help                show this help and exit\n"
            "\n"
            "Command-line options take precedence over environment variables.\n",
            program, MCS_MAX_THREADS, MAX_CONNECTIONS);
}

/**
 * @brief Reads the configuration from the environment and the command line.
 * @return 0 on success, 1 if the help was printed, -1 on invalid input.
 */
static int parse_arguments(int argc, char *argv[], server_config_t *cfg)
{
    const char *threads = getenv("MCS_THREADS");
    const char *prefix = getenv("MCS_PREFIX");
    const char *max_conn = getenv("MCS_MAX_CONN");
    const char *port = getenv("MCS_PORT");

    static const struct option long_options[] = {
        {"threads", required_argument, NULL, 'p'},
        {"prefix", required_argument, NULL, 's'},
        {"max-connections", required_argument, NULL, 'l'},
        {"port", required_argument, NULL, 't'},
        {"help", no_argument, NULL, 'h'},
        {NULL, 0, NULL, 0},
    };

    int opt;
    while ((opt = getopt_long(argc, argv, "p:s:l:t:h", long_options, NULL)) != -1) {
        switch (opt) {
        case 'p':
            threads = optarg;
            break;
        case 's':
            prefix = optarg;
            break;
        case 'l':
            max_conn = optarg;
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

    if (threads == NULL || prefix == NULL || max_conn == NULL || port == NULL) {
        const required_option_t required[] = {
            {threads, "-p/--threads"},
            {prefix, "-s/--prefix"},
            {max_conn, "-l/--max-connections"},
            {port, "-t/--port"},
        };
        report_missing_options(required, sizeof(required) / sizeof(required[0]));
        fprintf(stderr, "Try '%s --help' for more information.\n", argv[0]);
        return -1;
    }

    unsigned long value;
    if (!parse_uint(threads, 1, MCS_MAX_THREADS, &value)) {
        log_error("invalid number of threads '%s' (expected an integer between 1 and %d)", threads,
                  MCS_MAX_THREADS);
        return -1;
    }
    cfg->threads = (unsigned)value;

    if (!parse_uint(max_conn, 1, MAX_CONNECTIONS, &value)) {
        log_error("invalid number of connections '%s' (expected an integer between 1 and %d)",
                  max_conn, MAX_CONNECTIONS);
        return -1;
    }
    cfg->max_connections = (unsigned)value;

    if (!parse_uint(port, 1, 65535, &value)) {
        log_error("invalid port '%s' (expected an integer between 1 and 65535)", port);
        return -1;
    }
    cfg->port = (uint16_t)value;

    if (path_basename(prefix)[0] == '\0') {
        log_error("invalid prefix '%s' (it must not be empty or end with '/')", prefix);
        return -1;
    }
    cfg->prefix = prefix;
    return 0;
}

/** Fails early if the directory that will contain the output files is not
 *  usable, instead of discovering it at the first connection. */
static int check_output_directory(const char *prefix)
{
    const char *slash = strrchr(prefix, '/');
    char *dir;
    if (slash == NULL) {
        dir = strdup(".");
    } else if (slash == prefix) {
        dir = strdup("/");
    } else {
        dir = strndup(prefix, (size_t)(slash - prefix));
    }
    if (dir == NULL) {
        log_error_code(errno, "out of memory");
        return -1;
    }

    struct stat st;
    const bool usable = stat(dir, &st) == 0 && S_ISDIR(st.st_mode) && access(dir, W_OK | X_OK) == 0;
    if (!usable) {
        log_error("the output directory '%s' does not exist or is not writable", dir);
    }
    free(dir);
    return usable ? 0 : -1;
}

/* ------------------------------------------------------------------------ */
/* Connection handling (runs in the child process)                           */
/* ------------------------------------------------------------------------ */

static int send_ack(int conn, const char *code)
{
    return write_full(conn, code, PROTO_ACK_SIZE) == IO_OK ? 0 : -1;
}

static void report_receive_error(io_status_t status, const char *what, const char *peer)
{
    if (status == IO_EOF) {
        log_error("%s closed the connection before sending the complete %s", peer, what);
    } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
        log_error("timed out waiting for the %s from %s", what, peer);
    } else {
        log_error_code(errno, "cannot receive the %s from %s", what, peer);
    }
}

/** True if "<prefix>_<pid>_<name> (n).ext" cannot exceed OUTPUT_NAME_MAX. */
static bool output_name_fits(const char *prefix, size_t name_len)
{
    const size_t pid_digits = 10; /* pid_t is at most 2^31 - 1 */
    const size_t copy_suffix = 6; /* " (999)" */
    const size_t total =
        strlen(path_basename(prefix)) + 1 + pid_digits + 1 + name_len + copy_suffix;
    return total <= OUTPUT_NAME_MAX;
}

/**
 * Receives and validates the fixed header and the file name.
 * Invalid requests are answered with ACK_BAD_REQUEST.
 * @return 0 on success, -1 on error (already logged).
 */
static int receive_request(int conn, const char *peer, const server_config_t *cfg,
                           proto_header_t *header, char name[PROTO_MAX_FILENAME + 1])
{
    uint8_t raw[PROTO_HEADER_SIZE];
    io_status_t status = read_full(conn, raw, sizeof(raw));
    if (status != IO_OK) {
        report_receive_error(status, "header", peer);
        return -1;
    }
    proto_decode_header(raw, header);

    if (header->name_len == 0 || header->name_len > PROTO_MAX_FILENAME) {
        log_error("bad request from %s: invalid file name length (%u)", peer,
                  (unsigned)header->name_len);
        send_ack(conn, ACK_BAD_REQUEST);
        return -1;
    }
    if (header->length > PROTO_MAX_FILE_SIZE) {
        log_error("bad request from %s: file too large (%" PRIu64 " bytes, the maximum is %" PRIu64
                  ")",
                  peer, header->length, PROTO_MAX_FILE_SIZE);
        send_ack(conn, ACK_BAD_REQUEST);
        return -1;
    }

    status = read_full(conn, name, header->name_len);
    if (status != IO_OK) {
        report_receive_error(status, "file name", peer);
        return -1;
    }
    name[header->name_len] = '\0';

    if (!proto_filename_is_valid(name, header->name_len)) {
        log_error("bad request from %s: invalid file name", peer);
        send_ack(conn, ACK_BAD_REQUEST);
        return -1;
    }
    if (!output_name_fits(cfg->prefix, header->name_len)) {
        log_error("bad request from %s: the file name is too long for the output directory", peer);
        send_ack(conn, ACK_BAD_REQUEST);
        return -1;
    }
    return 0;
}

/**
 * Writes the decrypted message to "<prefix>_<pid>_<name>". If that file
 * already exists, " (1)", " (2)", ... is added before the extension. The file
 * is created with O_EXCL, so two processes can never pick the same name.
 */
static int save_message(const block_list_t *message, const char *prefix, const char *name)
{
    const pid_t pid = getpid();
    for (unsigned copy = 0; copy <= MAX_NAME_ATTEMPTS; copy++) {
        char *path = make_output_name(prefix, pid, name, copy);
        if (path == NULL) {
            log_error_code(ENOMEM, "cannot build the output file name");
            return -1;
        }

        const int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
        if (fd < 0) {
            const int err = errno;
            if (err != EEXIST) {
                log_error_code(err, "cannot create '%s'", path);
                free(path);
                return -1;
            }
            free(path);
            continue;
        }

        const io_status_t status = block_list_write(message, fd, false);
        const int write_errno = errno;
        const int close_rc = close(fd);
        if (status != IO_OK || close_rc != 0) {
            log_error_code(status != IO_OK ? write_errno : errno, "cannot write '%s'", path);
            unlink(path);
            free(path);
            return -1;
        }

        log_ok("saved '%s' (%" PRIu64 " byte(s))", path, message->length);
        free(path);
        return 0;
    }

    log_error("cannot find a free output file name for '%s'", name);
    return -1;
}

/**
 * Decrypts the message, sends the acknowledgement, closes the connection and
 * writes the file, in the order required by the assignment. The caller blocks
 * the critical signals for the whole duration of this function.
 */
static int decrypt_ack_and_save(int conn, const server_config_t *cfg, uint64_t key,
                                const char *name, block_list_t *message)
{
    unsigned threads_used = 0;
    if (block_list_xor(message, key, cfg->threads, &threads_used) != 0) {
        log_error_code(errno, "decryption failed");
        send_ack(conn, ACK_SERVER_ERROR);
        close(conn);
        return -1;
    }
    if (message->nblocks == 0) {
        log_info("the file is empty: nothing to decrypt");
    } else {
        log_ok("decrypted %zu block(s) of 64 bits using %u thread(s)", message->nblocks,
               threads_used);
    }

    if (send_ack(conn, ACK_OK) != 0) {
        /* The data is valid: keep going and save it anyway. */
        log_warn("cannot send the acknowledgement: %s", strerror(errno));
    }
    close(conn);

    return save_message(message, cfg->prefix, name);
}

/** Handles a whole client session. Runs in a dedicated child process. */
static int handle_connection(int conn, const char *peer, const server_config_t *cfg)
{
    const struct timeval timeout = {.tv_sec = RECEIVE_TIMEOUT_SECONDS, .tv_usec = 0};
    if (setsockopt(conn, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) != 0) {
        log_warn("cannot set the receive timeout: %s", strerror(errno));
    }

    proto_header_t header;
    char name[PROTO_MAX_FILENAME + 1];
    if (receive_request(conn, peer, cfg, &header, name) != 0) {
        close(conn);
        return -1;
    }
    log_info("receiving '%s' from %s: %" PRIu64 " byte(s)", name, peer, header.length);

    block_list_t message;
    if (block_list_create(&message, header.length, cfg->threads) != 0) {
        log_error_code(errno, "cannot allocate memory for %" PRIu64 " byte(s)", header.length);
        send_ack(conn, ACK_SERVER_ERROR);
        close(conn);
        return -1;
    }

    const io_status_t status = block_list_read(&message, conn, true);
    if (status != IO_OK) {
        report_receive_error(status, "ciphertext", peer);
        block_list_destroy(&message);
        close(conn);
        return -1;
    }

    /* Decryption and file writing must not be interrupted by SIGINT, SIGALRM,
     * SIGUSR1, SIGUSR2 or SIGTERM: block them, the worker threads inherit
     * the mask. Pending signals are delivered when the mask is restored. */
    sigset_t old_mask;
    if (block_critical_signals(&old_mask) != 0) {
        log_error_code(errno, "cannot block signals");
        send_ack(conn, ACK_SERVER_ERROR);
        block_list_destroy(&message);
        close(conn);
        return -1;
    }

    const int result = decrypt_ack_and_save(conn, cfg, header.key, name, &message);
    block_list_destroy(&message);

    if (restore_signal_mask(&old_mask) != 0) {
        log_warn("cannot restore the signal mask: %s", strerror(errno));
    }
    return result;
}

/* ------------------------------------------------------------------------ */
/* Main process                                                              */
/* ------------------------------------------------------------------------ */

/** Reaps terminated children (no zombies) and frees their connection slots. */
static void sigchld_handler(int sig)
{
    (void)sig;
    const int saved_errno = errno;
    while (waitpid(-1, NULL, WNOHANG) > 0) {
        sem_post(&g_free_slots); /* async-signal-safe */
    }
    errno = saved_errno;
}

static int install_sigchld_handler(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sigchld_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;
    return sigaction(SIGCHLD, &sa, NULL);
}

static void reset_sigchld_handler(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = SIG_DFL;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGCHLD, &sa, NULL);
}

static int open_listening_socket(uint16_t port)
{
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        log_error_code(errno, "cannot create the socket");
        return -1;
    }

    /* Allow restarting the server immediately, without waiting for the
     * TIME_WAIT state of old connections to expire. */
    const int yes = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) != 0) {
        log_warn("cannot set SO_REUSEADDR: %s", strerror(errno));
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);

    if (bind(fd, (const struct sockaddr *)&addr, sizeof(addr)) != 0) {
        log_error_code(errno, "cannot bind to port %u", (unsigned)port);
        close(fd);
        return -1;
    }
    if (listen(fd, SOMAXCONN) != 0) {
        log_error_code(errno, "cannot listen on port %u", (unsigned)port);
        close(fd);
        return -1;
    }
    return fd;
}

static void format_peer(const struct sockaddr_storage *addr, char *out, size_t size)
{
    char host[INET6_ADDRSTRLEN] = "?";
    unsigned port = 0;
    if (addr->ss_family == AF_INET) {
        const struct sockaddr_in *in4 = (const struct sockaddr_in *)addr;
        inet_ntop(AF_INET, &in4->sin_addr, host, sizeof(host));
        port = ntohs(in4->sin_port);
    } else if (addr->ss_family == AF_INET6) {
        const struct sockaddr_in6 *in6 = (const struct sockaddr_in6 *)addr;
        inet_ntop(AF_INET6, &in6->sin6_addr, host, sizeof(host));
        port = ntohs(in6->sin6_port);
    }
    snprintf(out, size, "%s:%u", host, port);
}

/** Accept loop: never returns unless a fatal error occurs. */
static int serve_forever(int listen_fd, const server_config_t *cfg)
{
    for (;;) {
        /* Wait for a free slot: at most `max_connections` children at once. */
        while (sem_wait(&g_free_slots) != 0) {
            if (errno != EINTR) {
                log_error_code(errno, "sem_wait failed");
                return -1;
            }
        }

        struct sockaddr_storage client_addr;
        socklen_t addr_len = sizeof(client_addr);
        const int conn = accept(listen_fd, (struct sockaddr *)&client_addr, &addr_len);
        if (conn < 0) {
            const int err = errno;
            sem_post(&g_free_slots);
            if (err != EINTR && err != ECONNABORTED) {
                log_error_code(err, "accept failed");
            }
            continue;
        }

        char peer[INET6_ADDRSTRLEN + 8];
        format_peer(&client_addr, peer, sizeof(peer));

        const pid_t pid = fork();
        if (pid < 0) {
            log_error_code(errno, "cannot create a process for %s", peer);
            close(conn);
            sem_post(&g_free_slots);
            continue;
        }

        if (pid == 0) {
            /* Child process: serve this client only, then exit. */
            close(listen_fd);
            reset_sigchld_handler();
            char tag[32];
            snprintf(tag, sizeof(tag), "server %ld", (long)getpid());
            log_set_tag(tag);
            const int result = handle_connection(conn, peer, cfg);
            exit(result == 0 ? EXIT_SUCCESS : EXIT_FAILURE);
        }

        log_info("connection from %s handled by process %ld", peer, (long)pid);
        close(conn);
    }
}

int main(int argc, char *argv[])
{
    log_init("server");

    server_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    const int parsed = parse_arguments(argc, argv, &cfg);
    if (parsed != 0) {
        return parsed > 0 ? EXIT_SUCCESS : EXIT_FAILURE;
    }

    if (check_output_directory(cfg.prefix) != 0) {
        return EXIT_FAILURE;
    }
    if (ignore_sigpipe() != 0) {
        log_error_code(errno, "cannot ignore SIGPIPE");
        return EXIT_FAILURE;
    }
    if (sem_init(&g_free_slots, 0, cfg.max_connections) != 0) {
        log_error_code(errno, "cannot initialise the semaphore");
        return EXIT_FAILURE;
    }
    if (install_sigchld_handler() != 0) {
        log_error_code(errno, "cannot install the SIGCHLD handler");
        return EXIT_FAILURE;
    }

    const int listen_fd = open_listening_socket(cfg.port);
    if (listen_fd < 0) {
        return EXIT_FAILURE;
    }
    log_info("listening on port %u (threads: %u, max connections: %u, output prefix: '%s')",
             (unsigned)cfg.port, cfg.threads, cfg.max_connections, cfg.prefix);

    const int result = serve_forever(listen_fd, &cfg);
    close(listen_fd);
    sem_destroy(&g_free_slots);
    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
