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

#define BLOCK 8
#define CHINB 8
#define MAX64 18446744073709551615UL
#define RED     "\x1b[91m"
#define GREEN   "\x1b[92m"
#define YELLOW   "\x1b[93m"
#define MAGENTA   "\x1b[95m"
#define BLUE   "\x1b[94m"
#define BOLD    "\x1b[1m"
#define RESET   "\x1b[0m"

typedef struct _th_args_s {
    int thread_num; 
    long int len; 
    char * buffer;
    unsigned long long int key;
    int p;
} th_args_s;

// Parametri per il client
typedef struct {
    char *input_file;           // Nome del file da cifrare
    unsigned long long key;     // Chiave a 64 bit per XOR
    int p;                      // Grado di parallelismo (numero thread)
    char *ip;                   // Indirizzo IP del server
    int port;                   // Porta su cui è in ascolto il server
} ClientParams;

void error(const char *msg);

static void* safe_malloc(size_t n, unsigned long line);
#define SAFEMALLOC(n) safe_malloc(n, __LINE__)

int encdec(size_t size, long n, unsigned long long int key, int p, char *buffer);

const char* get_filename(const char *path);

int parse_client_args(int argc, char *argv[], ClientParams *params);

unsigned long long int convert_string_key(const char *str);

int receive_ack(int sockfd, char *ack_out, size_t ack_size);

#endif