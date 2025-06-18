#ifndef SERVER_PARAMS_H
#define SERVER_PARAMS_H

#include <stdio.h>      // Per printf, fprintf
#include <stdlib.h>     // Per getenv, atoi, strtoull, EXIT_SUCCESS/FAILURE
#include <unistd.h>     // Per getopt
#include <string.h>     // Per operazioni su stringhe (non indispensabile qui)

// Parametri per il server
typedef struct {
    int p;                      // Grado di parallelismo
    char *s;                    // Prefisso per file di output
    int l;                      // Numero di connessioni concorrenti
    int port;                   // Porta su cui è in ascolto
} ServerParams;

// Prototipi delle funzioni
int parse_server_args(int argc, char *argv[], ServerParams *params);

#endif // SERVER_PARAMS_H