#ifndef CLIENT_H
#define CLIENT_H

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netdb.h>              // defines the structure hostent
#include <bits/getopt_core.h>   //Per getopt, optarg
#include <pthread.h>
#include <sys/stat.h>
#include <math.h>
#include <signal.h>
#include <spawn.h>
#include <ctype.h>
#include <bits/sigaction.h>
#include <errno.h>
#include <stdbool.h>

#define BLOCK 8
#define CHINB 8
#define MAX64 18446744073709551615UL
#define RED     "\x1b[91m"
#define GREEN   "\x1b[92m"
#define YELLOW  "\x1b[93m"
#define MAGENTA "\x1b[95m"
#define BLUE    "\x1b[94m"
#define BOLD    "\x1b[1m"
#define RESET   "\x1b[0m"

/**
 * @struct th_args_s
 * @brief Structure containing arguments passed to each XOR worker thread.
 *
 * Each thread receives an instance of this structure to determine which blocks
 * of the buffer it should process and with which XOR key. This allows parallel
 * and independent transformation of the buffer.
 *
 * @var th_args_s::thread_num
 * The unique index of the thread (used to compute which blocks to process).
 * @var th_args_s::len
 * The total number of 64-bit blocks in the buffer.
 * @var th_args_s::buffer
 * Pointer to the buffer that will be encoded/decoded.
 * @var th_args_s::key
 * The 64-bit key used for XOR encoding/decoding.
 * @var th_args_s::p
 * The total number of threads used (degree of parallelism).
 */
typedef struct _th_args_s {
    int thread_num; 
    long int len; 
    char * buffer;
    unsigned long long int key;
    int p;
} th_args_s;

/**
 * @struct ClientParams
 * @brief Structure representing all parameters required by the client.
 *
 * This structure holds the information necessary for the client to encrypt
 * a file and connect to the server to send the result.
 *
 * @var ClientParams::input_file
 * The name of the input file to be encrypted.
 * @var ClientParams::key
 * The 64-bit XOR key used to encode the file.
 * @var ClientParams::p
 * The number of threads to use for parallel processing.
 * @var ClientParams::ip
 * The IP address of the server to connect to.
 * @var ClientParams::port
 * The port on which the server is listening.
 */
typedef struct {
    char *input_file;           // Nome del file da cifrare
    unsigned long long key;     // Chiave a 64 bit per XOR
    int p;                      // Grado di parallelismo (numero thread)
    char *ip;                   // Indirizzo IP del server
    int port;                   // Porta su cui è in ascolto il server
} ClientParams;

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
 * @brief Receives an acknowledgment message from a socket.
 *
 * This function reads an acknowledgment string from the given socket descriptor
 * and stores it in the provided buffer. The buffer is cleared before reading,
 * and a null terminator is ensured by reading at most `ack_size - 1` bytes.
 *
 * @param sockfd The file descriptor of the socket to read from.
 * @param ack_out A pointer to the buffer where the acknowledgment will be stored.
 * @param ack_size The size of the buffer `ack_out`.
 * @return The number of bytes read on success, or -1 on failure.
 */
const char* get_filename(const char *path);

/**
 * @brief Parses command-line arguments and environment variables for the client.
 *
 * This function fills a ClientParams structure with values parsed from command-line
 * arguments or environment variables. The accepted command-line options are:
 *
 * - `-f <input_file>`: Name of the file to encrypt.
 * - `-k <key>`: Encryption key (64-bit, can be decimal number or string up to 8 characters).
 * - `-p <parallelism>`: Number of threads to use for XOR processing.
 * - `-a <ip_address>`: Server IP address to connect to.
 * - `-t <port>`: Server port to connect to.
 *
 * If a parameter is not passed via command-line, the function attempts to retrieve it
 * from the environment using the following variable names:
 * `INPUT_FILE`, `KEY`, `P`, `SERVER_IP`, `PORT`.
 *
 * The function validates the presence and correctness of all mandatory parameters.
 *
 * @param argc Argument count from main.
 * @param argv Argument vector from main.
 * @param params Pointer to a ClientParams structure to be filled.
 * @return 0 on success, -1 on error (invalid input or missing required arguments).
 */
int parse_client_args(int argc, char *argv[], ClientParams *params);

/**
 * @brief Checks if a string represents a valid positive integer.
 *
 * This function verifies that the input string is not NULL or empty,
 * and that it contains only decimal digit characters (0-9).
 * It is used to validate numeric input provided via command-line
 * arguments or environment variables, such as the `-p` (parallelism)
 * and `-t` (port) parameters.
 *
 * @param str Pointer to the string to be validated.
 * @return true if the string is a valid positive integer, false otherwise.
 */
bool is_positive_integer(const char *str);

/**
 * @brief Converts a string into a 64-bit unsigned integer key.
 *
 * This function interprets the input string as either:
 * - A decimal number (e.g., "123456789") and converts it to a 64-bit unsigned integer.
 * - A string of up to 8 characters, each character packed into a byte in the final key.
 *
 * The function first trims leading spaces and checks if the string is numeric. If it is,
 * it attempts conversion using `strtoull`. If not, the function encodes the string
 * into a 64-bit integer by shifting each character into position.
 *
 * @param str The input string representing the key.
 * @return The 64-bit unsigned integer key.
 * @note If the string is longer than 8 characters and not a valid number,
 *       the function prints an error and terminates the program.
 */
unsigned long long int convert_string_key(const char *str);

/**
 * @brief Receives an acknowledgment message from a socket.
 *
 * This function reads an acknowledgment string from the given socket descriptor
 * and stores it in the provided buffer. The buffer is cleared before reading,
 * and a null terminator is ensured by reading at most `ack_size - 1` bytes.
 *
 * @param sockfd The file descriptor of the socket to read from.
 * @param ack_out A pointer to the buffer where the acknowledgment will be stored.
 * @param ack_size The size of the buffer `ack_out`.
 * @return The number of bytes read on success, or -1 on failure.
 */
int receive_ack(int sockfd, char *ack_out, size_t ack_size);

#endif