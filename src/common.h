/**
 * @file common.h
 * @brief Utilities shared by the client and the server: logging, argument
 *        parsing, robust I/O, byte-order helpers and signal management.
 */
#ifndef MCS_COMMON_H
#define MCS_COMMON_H

#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

/** Upper bound for the number of worker threads (-p). */
#define MCS_MAX_THREADS 1024

/* ------------------------------------------------------------------------ */
/* Logging                                                                   */
/* ------------------------------------------------------------------------ */

/**
 * @brief Initialises the logger.
 *
 * Colours are enabled only when the corresponding stream is a terminal and
 * the NO_COLOR environment variable (https://no-color.org) is not set.
 *
 * @param tag Optional tag printed in front of every message (may be NULL).
 */
void log_init(const char *tag);

/** @brief Changes the tag printed in front of every message (may be NULL). */
void log_set_tag(const char *tag);

#if defined(__GNUC__) || defined(__clang__)
#define MCS_PRINTF(fmt_idx, args_idx) __attribute__((format(printf, fmt_idx, args_idx)))
#else
#define MCS_PRINTF(fmt_idx, args_idx)
#endif

/** @brief Prints an informational message on stdout. */
void log_info(const char *fmt, ...) MCS_PRINTF(1, 2);

/** @brief Prints a success message on stdout. */
void log_ok(const char *fmt, ...) MCS_PRINTF(1, 2);

/** @brief Prints a warning on stderr. */
void log_warn(const char *fmt, ...) MCS_PRINTF(1, 2);

/** @brief Prints an error on stderr. */
void log_error(const char *fmt, ...) MCS_PRINTF(1, 2);

/**
 * @brief Prints an error on stderr followed by the description of @p err.
 *
 * @param err An errno value (e.g. the current errno).
 */
void log_error_code(int err, const char *fmt, ...) MCS_PRINTF(2, 3);

/* ------------------------------------------------------------------------ */
/* Argument parsing                                                          */
/* ------------------------------------------------------------------------ */

/**
 * @brief Parses a decimal unsigned integer and checks that it is in range.
 *
 * Unlike atoi()/strtoul(), the whole string must be made of decimal digits:
 * signs, spaces, trailing garbage ("3abc") and overflowing values are rejected.
 *
 * @param str String to parse.
 * @param min Minimum accepted value (inclusive).
 * @param max Maximum accepted value (inclusive).
 * @param out Where the parsed value is stored on success.
 * @return true on success, false if the string is invalid or out of range.
 */
bool parse_uint(const char *str, unsigned long min, unsigned long max, unsigned long *out);

/** @brief A mandatory option and the value it received (NULL if missing). */
typedef struct {
    const char *value; /**< Value from the command line or the environment. */
    const char *name;  /**< Option name shown to the user, e.g. "-f/--file". */
} required_option_t;

/** @brief Logs one error listing every option whose value is NULL. */
void report_missing_options(const required_option_t *options, size_t count);

/**
 * @brief Converts a user-supplied key into a 64-bit integer.
 *
 * - A string made only of decimal digits is parsed as a number in
 *   [0, 2^64 - 1] (e.g. "12345").
 * - Any other string of 1 to 8 characters is interpreted as raw bytes, the
 *   first character being the most significant byte (e.g. "emiliano").
 *
 * @param str The key as typed by the user.
 * @param out Where the key is stored on success.
 * @return NULL on success, otherwise a static string describing the error.
 */
const char *parse_key(const char *str, uint64_t *out);

/* ------------------------------------------------------------------------ */
/* Robust I/O                                                                */
/* ------------------------------------------------------------------------ */

/** @brief Result of read_full(). */
typedef enum {
    IO_OK = 0,    /**< All the requested bytes were transferred. */
    IO_EOF = 1,   /**< End of file / peer closed the connection too early. */
    IO_ERROR = -1 /**< A system call failed; errno describes the error. */
} io_status_t;

/**
 * @brief Reads exactly @p len bytes, retrying on short reads and EINTR.
 */
io_status_t read_full(int fd, void *buf, size_t len);

/**
 * @brief Writes exactly @p len bytes, retrying on short writes and EINTR.
 */
io_status_t write_full(int fd, const void *buf, size_t len);

/* ------------------------------------------------------------------------ */
/* Byte order helpers (wire format is big-endian / network order)           */
/* ------------------------------------------------------------------------ */

static inline void store_be64(uint8_t *dst, uint64_t value)
{
    for (int i = 7; i >= 0; i--) {
        dst[i] = (uint8_t)(value & 0xFFu);
        value >>= 8;
    }
}

static inline uint64_t load_be64(const uint8_t *src)
{
    uint64_t value = 0;
    for (int i = 0; i < 8; i++) {
        value = (value << 8) | src[i];
    }
    return value;
}

static inline void store_be16(uint8_t *dst, uint16_t value)
{
    dst[0] = (uint8_t)(value >> 8);
    dst[1] = (uint8_t)(value & 0xFFu);
}

static inline uint16_t load_be16(const uint8_t *src)
{
    return (uint16_t)((src[0] << 8) | src[1]);
}

/* ------------------------------------------------------------------------ */
/* Signals                                                                   */
/* ------------------------------------------------------------------------ */

/**
 * @brief Blocks SIGINT, SIGALRM, SIGUSR1, SIGUSR2 and SIGTERM for the
 *        calling thread. Threads created afterwards inherit the mask.
 *
 * Blocked signals are not lost: they stay pending and are delivered as soon
 * as the previous mask is restored with restore_signal_mask().
 *
 * @param old_mask Receives the previous signal mask.
 * @return 0 on success, -1 on failure.
 */
int block_critical_signals(sigset_t *old_mask);

/**
 * @brief Restores a signal mask saved by block_critical_signals().
 * @return 0 on success, -1 on failure.
 */
int restore_signal_mask(const sigset_t *old_mask);

/**
 * @brief Ignores SIGPIPE so that writing to a closed socket returns EPIPE
 *        instead of silently killing the process.
 * @return 0 on success, -1 on failure.
 */
int ignore_sigpipe(void);

/* ------------------------------------------------------------------------ */
/* Misc                                                                      */
/* ------------------------------------------------------------------------ */

/**
 * @brief Returns the last component of a path ("dir/file.txt" -> "file.txt").
 *
 * The returned pointer points inside @p path; nothing is allocated.
 */
const char *path_basename(const char *path);

/**
 * @brief Builds the name of an output file: "<prefix>_<pid>_<name>".
 *
 * When @p copy is greater than zero, " (<copy>)" is inserted before the
 * extension of @p name, e.g. "out_42_notes (1).txt". Names starting with a
 * dot (".bashrc") are treated as having no extension.
 *
 * @return A newly allocated string (to be freed by the caller), or NULL if
 *         memory allocation fails.
 */
char *make_output_name(const char *prefix, pid_t pid, const char *name, unsigned copy);

#endif /* MCS_COMMON_H */
