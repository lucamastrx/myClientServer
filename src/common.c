/**
 * @file common.c
 * @brief Implementation of the helpers declared in common.h.
 */
#include "common.h"

#include <ctype.h>
#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ------------------------------------------------------------------------ */
/* Logging                                                                   */
/* ------------------------------------------------------------------------ */

#define ANSI_RED    "\x1b[91m"
#define ANSI_GREEN  "\x1b[92m"
#define ANSI_YELLOW "\x1b[93m"
#define ANSI_BLUE   "\x1b[94m"
#define ANSI_BOLD   "\x1b[1m"
#define ANSI_RESET  "\x1b[0m"

#define LOG_LINE_MAX 1024

typedef enum { LEVEL_INFO, LEVEL_OK, LEVEL_WARN, LEVEL_ERROR } log_level_t;

static bool g_color_stdout = false;
static bool g_color_stderr = false;
static char g_tag[64] = "";

void log_init(const char *tag)
{
    const bool no_color = getenv("NO_COLOR") != NULL;
    g_color_stdout = !no_color && isatty(STDOUT_FILENO);
    g_color_stderr = !no_color && isatty(STDERR_FILENO);
    log_set_tag(tag);
}

void log_set_tag(const char *tag)
{
    if (tag == NULL) {
        g_tag[0] = '\0';
    } else {
        snprintf(g_tag, sizeof(g_tag), "%s", tag);
    }
}

static void log_vprint(log_level_t level, const char *fmt, va_list ap, const char *suffix)
    MCS_PRINTF(2, 0);

static void log_vprint(log_level_t level, const char *fmt, va_list ap, const char *suffix)
{
    FILE *stream = (level == LEVEL_WARN || level == LEVEL_ERROR) ? stderr : stdout;
    const bool color = (stream == stderr) ? g_color_stderr : g_color_stdout;

    const char *label = "";
    const char *label_color = "";
    const char *text_color = "";
    switch (level) {
    case LEVEL_INFO:
        break;
    case LEVEL_OK:
        text_color = ANSI_GREEN;
        break;
    case LEVEL_WARN:
        label = "warning: ";
        label_color = ANSI_BOLD ANSI_YELLOW;
        break;
    case LEVEL_ERROR:
        label = "error: ";
        label_color = ANSI_BOLD ANSI_RED;
        break;
    }

    char message[LOG_LINE_MAX];
    const int len = vsnprintf(message, sizeof(message), fmt, ap);
    if (suffix != NULL && len >= 0 && (size_t)len < sizeof(message)) {
        snprintf(message + len, sizeof(message) - (size_t)len, ": %s", suffix);
    }

    char tag_part[sizeof(g_tag) + 16] = "";
    if (g_tag[0] != '\0') {
        snprintf(tag_part, sizeof(tag_part), "%s[%s]%s ", color ? ANSI_BLUE : "", g_tag,
                 color ? ANSI_RESET : "");
    }
    char label_part[32] = "";
    if (label[0] != '\0') {
        snprintf(label_part, sizeof(label_part), "%s%s%s", color ? label_color : "", label,
                 color ? ANSI_RESET : "");
    }
    const bool color_text = color && text_color[0] != '\0';

    /* One call per line, followed by a flush: lines written at the same time
     * by different processes (server children) do not get interleaved. */
    fprintf(stream, "%s%s%s%s%s\n", tag_part, label_part, color_text ? text_color : "", message,
            color_text ? ANSI_RESET : "");
    fflush(stream);
}

void log_info(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    log_vprint(LEVEL_INFO, fmt, ap, NULL);
    va_end(ap);
}

void log_ok(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    log_vprint(LEVEL_OK, fmt, ap, NULL);
    va_end(ap);
}

void log_warn(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    log_vprint(LEVEL_WARN, fmt, ap, NULL);
    va_end(ap);
}

void log_error(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    log_vprint(LEVEL_ERROR, fmt, ap, NULL);
    va_end(ap);
}

void log_error_code(int err, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    log_vprint(LEVEL_ERROR, fmt, ap, strerror(err));
    va_end(ap);
}

/* ------------------------------------------------------------------------ */
/* Argument parsing                                                          */
/* ------------------------------------------------------------------------ */

static bool is_all_digits(const char *str)
{
    if (str == NULL || *str == '\0') {
        return false;
    }
    for (const char *c = str; *c != '\0'; c++) {
        if (!isdigit((unsigned char)*c)) {
            return false;
        }
    }
    return true;
}

bool parse_uint(const char *str, unsigned long min, unsigned long max, unsigned long *out)
{
    if (!is_all_digits(str)) {
        return false;
    }

    errno = 0;
    char *end = NULL;
    const unsigned long value = strtoul(str, &end, 10);
    if (errno == ERANGE || end == NULL || *end != '\0') {
        return false;
    }
    if (value < min || value > max) {
        return false;
    }

    *out = value;
    return true;
}

void report_missing_options(const required_option_t *options, size_t count)
{
    char missing[256] = "";
    size_t used = 0;
    for (size_t i = 0; i < count; i++) {
        if (options[i].value == NULL && used < sizeof(missing)) {
            const int n = snprintf(missing + used, sizeof(missing) - used, " %s", options[i].name);
            if (n > 0) {
                used += (size_t)n;
            }
        }
    }
    log_error("missing required option(s):%s", missing);
}

const char *parse_key(const char *str, uint64_t *out)
{
    if (str == NULL || *str == '\0') {
        return "the key must not be empty";
    }

    if (is_all_digits(str)) {
        errno = 0;
        char *end = NULL;
        const unsigned long long value = strtoull(str, &end, 10);
        if (errno == ERANGE || end == NULL || *end != '\0') {
            return "a numeric key must fit in 64 bits (max 18446744073709551615)";
        }
        *out = (uint64_t)value;
        return NULL;
    }

    const size_t len = strlen(str);
    if (len > 8) {
        return "a text key must be at most 8 characters long (64 bits)";
    }

    uint64_t value = 0;
    for (size_t i = 0; i < len; i++) {
        value = (value << 8) | (unsigned char)str[i];
    }
    *out = value;
    return NULL;
}

/* ------------------------------------------------------------------------ */
/* Robust I/O                                                                */
/* ------------------------------------------------------------------------ */

io_status_t read_full(int fd, void *buf, size_t len)
{
    uint8_t *cursor = buf;
    while (len > 0) {
        const ssize_t n = read(fd, cursor, len);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return IO_ERROR;
        }
        if (n == 0) {
            return IO_EOF;
        }
        cursor += n;
        len -= (size_t)n;
    }
    return IO_OK;
}

io_status_t write_full(int fd, const void *buf, size_t len)
{
    const uint8_t *cursor = buf;
    while (len > 0) {
        const ssize_t n = write(fd, cursor, len);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return IO_ERROR;
        }
        if (n == 0) {
            errno = EIO;
            return IO_ERROR;
        }
        cursor += n;
        len -= (size_t)n;
    }
    return IO_OK;
}

/* ------------------------------------------------------------------------ */
/* Signals                                                                   */
/* ------------------------------------------------------------------------ */

int block_critical_signals(sigset_t *old_mask)
{
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGINT);
    sigaddset(&set, SIGALRM);
    sigaddset(&set, SIGUSR1);
    sigaddset(&set, SIGUSR2);
    sigaddset(&set, SIGTERM);

    const int rc = pthread_sigmask(SIG_BLOCK, &set, old_mask);
    if (rc != 0) {
        errno = rc;
        return -1;
    }
    return 0;
}

int restore_signal_mask(const sigset_t *old_mask)
{
    const int rc = pthread_sigmask(SIG_SETMASK, old_mask, NULL);
    if (rc != 0) {
        errno = rc;
        return -1;
    }
    return 0;
}

int ignore_sigpipe(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = SIG_IGN;
    sigemptyset(&sa.sa_mask);
    return sigaction(SIGPIPE, &sa, NULL);
}

/* ------------------------------------------------------------------------ */
/* Misc                                                                      */
/* ------------------------------------------------------------------------ */

const char *path_basename(const char *path)
{
    const char *slash = strrchr(path, '/');
    return slash != NULL ? slash + 1 : path;
}

char *make_output_name(const char *prefix, pid_t pid, const char *name, unsigned copy)
{
    /* Split "notes.txt" into stem "notes" and extension ".txt". A leading dot
     * (hidden file) is part of the stem, not an extension. */
    const char *dot = strrchr(name, '.');
    if (dot == name) {
        dot = NULL;
    }
    const size_t stem_len = dot != NULL ? (size_t)(dot - name) : strlen(name);
    const char *extension = dot != NULL ? dot : "";

    char copy_suffix[16] = "";
    if (copy > 0) {
        snprintf(copy_suffix, sizeof(copy_suffix), " (%u)", copy);
    }

    const int needed = snprintf(NULL, 0, "%s_%ld_%.*s%s%s", prefix, (long)pid, (int)stem_len, name,
                                copy_suffix, extension);
    if (needed < 0) {
        return NULL;
    }

    char *result = malloc((size_t)needed + 1);
    if (result == NULL) {
        return NULL;
    }
    snprintf(result, (size_t)needed + 1, "%s_%ld_%.*s%s%s", prefix, (long)pid, (int)stem_len, name,
             copy_suffix, extension);
    return result;
}
