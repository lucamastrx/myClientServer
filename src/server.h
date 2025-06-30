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

#define BLOCK 8
#define CHINB 8
#define RED     "\x1b[31m"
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

// Struttura che rappresenta tutti i parametri necessari al server
typedef struct {
    int p;                                      // Grado di parallelismo (numero thread)
    char *s;                                    // Prefisso per il nome dei file di output
    int l;                                      // Numero di connessioni concorrentemente gestite dal server
    int port;                                   // Porta su cui è in ascolto il server
} ServerParams;

void error(const char *msg);

static void* safe_malloc(size_t n, unsigned long line);
#define SAFEMALLOC(n) safe_malloc(n, __LINE__)

int encdec(size_t size, long n, unsigned long long int key, int p, char *buffer);

int parse_server_args(int argc, char *argv[], ServerParams *params);
char* new_filename(const char *str_suffix, int n);

// Handler per il segnale SIGCHLD
// Questo gestore viene chiamato quando un processo figlio termina. serve per evitare processi zombie.
void sigchld_handler(int sig);

// Funzione per inviare un acknowledgment al client
int send_ack(int sockfd, char* msg);

#endif