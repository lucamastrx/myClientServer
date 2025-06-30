#ifndef SERVER_H
#define SERVER_H

#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <sys/types.h> 
#include <sys/socket.h>
#include <netinet/in.h>
#include <bits/getopt_core.h>   //Per getopt, optarg
#include <pthread.h>
#include <sys/stat.h>
#include <math.h>
#include <signal.h>
#include <sys/wait.h>
#include <spawn.h>
#include <bits/sigaction.h> // da togliere
#include <asm-generic/signal-defs.h>        // non so se serve per SA_RESTART
#include <semaphore.h>
#include <sys/mman.h>
#include <ctype.h>

#define BLOCK 8
#define CHINB 8
#define RED     "\x1b[91m"
#define GREEN   "\x1b[92m"
#define YELLOW  "\x1b[93m"
#define MAGENTA "\x1b[95m"
#define BLUE    "\x1b[94m"
#define BOLD    "\x1b[1m"
#define RESET   "\x1b[0m"

/**
 * @struct th_args_s
 * @brief Structure containing arguments passed to each worker thread.
 *
 * This structure holds all the necessary parameters for a thread to perform
 * XOR operations on a memory buffer.
 *
 * @var th_args_s::thread_num
 * The thread's unique identifier (used to compute buffer indices).
 * @var th_args_s::len
 * The total number of 64-bit blocks in the buffer.
 * @var th_args_s::buffer
 * Pointer to the buffer to be processed (must be 64-bit aligned).
 * @var th_args_s::key
 * The 64-bit key used for XOR transformation.
 * @var th_args_s::p
 * The total number of threads (degree of parallelism).
 */
typedef struct _th_args_s {
    int thread_num; 
    long int len; 
    char * buffer;
    unsigned long long int key;
    int p;
} th_args_s;

/**
 * @struct ServerParams
 * @brief Structure representing all server configuration parameters.
 *
 * This structure is used to configure the server behavior at runtime.
 *
 * @var ServerParams::p
 * The degree of parallelism (number of threads).
 * @var ServerParams::s
 * The prefix used to name output files.
 * @var ServerParams::l
 * The number of concurrent connections the server should handle.
 * @var ServerParams::port
 * The port number on which the server listens for incoming connections.
 */
typedef struct {
    int p;                                      // Grado di parallelismo (numero thread)
    char *s;                                    // Prefisso per il nome dei file di output
    int l;                                      // Numero di connessioni concorrentemente gestite dal server
    int port;                                   // Porta su cui è in ascolto il server
} ServerParams;

/**
 * @brief Prints an error message and exits the program.
 *
 * This function prints the specified error message to stderr using perror(),
 * then terminates the program with a failure status.
 *
 * @param msg The error message to be displayed.
 */
void error(const char *msg);

/**
 * @brief Allocates memory safely and exits on allocation failure.
 *
 * This helper function wraps malloc and ensures that if memory allocation fails,
 * an error message is printed (including the source line number), and the program exits.
 *
 * @param n Number of bytes to allocate.
 * @param line Line number from which the allocation was requested (usually passed using __LINE__).
 * @return Pointer to the allocated memory block.
 */
static void* safe_malloc(size_t n, unsigned long line);
#define SAFEMALLOC(n) safe_malloc(n, __LINE__)

/**
 * @brief Performs XOR-based encoding/decoding on a buffer using multiple threads.
 *
 * This function divides the work among `p` threads, each of which applies an XOR transformation
 * using the specified 64-bit `key` on portions of the buffer. It ensures that all threads are
 * correctly created and joined. If thread creation or joining fails, the function frees all
 * resources and returns -1.
 *
 * @param size The size (in bytes) of the buffer (unused in the function body).
 * @param n The number of 64-bit blocks to process in the buffer.
 * @param key The 64-bit key used for XOR encoding/decoding.
 * @param p The number of threads to use (degree of parallelism).
 * @param buffer Pointer to the buffer to be encoded/decoded.
 * @return 0 on success, -1 on failure.
 */
int encdec(size_t size, long n, unsigned long long int key, int p, char *buffer);

/**
 * @brief Thread function to perform XOR transformation on buffer blocks.
 *
 * Each thread receives a subset of blocks and applies an XOR operation
 * using a provided 64-bit key. Threads operate on distinct memory blocks,
 * eliminating the need for synchronization primitives.
 *
 * @param ptr Pointer to a th_args_s structure containing thread-specific arguments.
 * @return Always returns NULL.
 */
void *thread_xor_blocks(void *ptr);

/**
 * @brief Parses and validates server parameters from command-line arguments or environment variables.
 *
 * This function extracts server configuration options either from the command-line (via getopt)
 * or from environment variables (P, L, PORT, PREFIX_OUTPUT_FILE). It validates the presence and
 * correctness of required parameters (parallelism, connections, port, and prefix). If a parameter
 * is missing or invalid, an error is printed and the function returns -1.
 *
 * @param argc The number of command-line arguments.
 * @param argv Array of command-line argument strings.
 * @param params Pointer to a ServerParams structure to be filled with parsed values.
 * @return 0 on success, -1 if required arguments are missing or invalid.
 */
int parse_server_args(int argc, char *argv[], ServerParams *params);

/**
 * @brief Checks if a string represents a valid positive integer.
 *
 * This function verifies that the provided string is not NULL or empty,
 * and that all of its characters are decimal digits (0–9). It is typically
 * used to validate numeric input provided through command-line arguments
 * or environment variables, such as for parameters like port, parallelism,
 * or connection limits.
 *
 * @param str Pointer to the string to be checked.
 * @return true if the string is a valid positive integer, false otherwise.
 */
bool is_positive_integer(const char *str);

/**
 * @brief Generates a unique filename by appending a numerical suffix.
 *
 * This function takes an input string (typically a filename) and generates a new, unique
 * filename by appending the number `n` in parentheses. If the input string has a file
 * extension, the suffix is inserted before the extension. If the generated filename already
 * exists, the function recursively increments `n` until a unique name is found.
 *
 * @param str_suffix The base filename (can include an extension).
 * @param n The numeric suffix to start with.
 * @return A dynamically allocated string containing the new filename.
 *         The caller is responsible for freeing the returned string.
 */
char* new_filename(const char *str_suffix, int n);

// Handler per il segnale SIGCHLD
// Questo gestore viene chiamato quando un processo figlio termina. serve per evitare processi zombie.
/**
 * @brief Signal handler for SIGCHLD to clean up zombie child processes.
 *
 * This function handles the SIGCHLD signal by calling waitpid() with WNOHANG in a loop
 * to reap any terminated child processes without blocking. For each child reaped, it
 * posts to a semaphore to signal that a new connection can be accepted.
 *
 * @param sig Signal number (unused).
 */
void sigchld_handler(int sig);

/**
 * @brief Sends an acknowledgment message to a socket.
 *
 * This function writes a message to the given socket file descriptor. If the message
 * exceeds 256 characters, an error is printed and the function returns -1.
 *
 * @param sockfd The socket file descriptor to which the message is sent.
 * @param msg The null-terminated string message to send (max length: 256 characters).
 * @return The number of bytes written on success, or -1 on error (e.g., message too long).
 */
int send_ack(int sockfd, char* msg);

#endif