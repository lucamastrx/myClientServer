#ifndef CLIENTS_PARAMS_H
#define CLIENTS_PARAMS_H

#include <stdio.h>      // Per printf, fprintf
#include <stdlib.h>     // Per getenv, atoi, strtoull, EXIT_SUCCESS/FAILURE
#include <unistd.h>     // Per getopt
#include <string.h>     // Per operazioni su stringhe (non indispensabile qui)

// Parametri per il client
typedef struct {
    char *input_file;           // Nome del file da cifrare
    unsigned long long key;     // Chiave a 64 bit per XOR
    int p;                      // Grado di parallelismo (numero thread)
    char *ip;                   // Indirizzo IP del server
} ClientParams;

// Prototipi delle funzioni
int parse_client_args(int argc, char *argv[], ClientParams *params);

#endif // CLIENTS_PARAMS_H