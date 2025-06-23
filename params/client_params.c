#include <stdio.h>      // Per printf, fprintf
#include <stdlib.h>     // Per getenv, atoi, strtoull, EXIT_SUCCESS/FAILURE
#include <bits/getopt_core.h>   //Per getopt, optarg
#include "client_params.h"


unsigned long long int convert_string_key(const char *str);

// Funzione di parsing dei parametri Client
int parse_client_args(int argc, char *argv[], ClientParams *params) {
    int opt;

    // Inizializza i valori con le variabili d'ambiente, se presenti
    params->input_file = getenv("INPUT_FILE");
    params->ip = getenv("SERVER_IP");
    
    char *env_key = getenv("KEY");
    char *env_p = getenv("P");
    char *env_port = getenv("PORT");

    if (env_key) params->key = convert_string_key(env_key);
    if (env_p) params->p = atoi(env_p);                     //atoi converte una stringa in un intero
    if (env_port) params->port = atoi(env_port);

    // getopt: -f file, -k key, -p parallelismo, -a address
    while ((opt = getopt(argc, argv, "f:k:p:a:t:")) != -1) {
        switch (opt) {
            case 'f':
                params->input_file = optarg;
                break;
            case 'k':
                params->key = convert_string_key(optarg);
                break;
            case 'p':
                params->p = atoi(optarg);
                break;
            case 'a':
                params->ip = optarg;
                break;
            case 't':
                params->port = atoi(optarg);
                break;
            default:
                fprintf(stderr, "Usage: %s -f input_file -k key -p parallelism -a ip_address -t port\n", argv[0]);
                return -1;
        }
    }

    // Verifica che i parametri richiesti siano tutti presenti
    if (!params->input_file || !params->ip || params->key == 0 || params->p == 0 || params->port == 0) {
        //fprintf(stderr, "Missing parameters. Provide via command-line or environment.\n");
        perror("Missing parameters. Provide via command-line or environment");
        fprintf(stderr, "Usage: %s -f input_file -k key -p parallelism -a ip_address -t port\n", argv[0]);
        return -1;
    }

    // Verifica che la porta sia compresa tra 1 e 65535
    if (params->port < 1 || params->port > 65535) {
        perror("Error: port must be between 1 and 65535");
        fprintf(stderr, "Error: port must be between 1 and 65535\n");
        return -1;
    }

    return 0;
}

// Converte una stringa in un intero lungo senza segno (unsigned long long int)
unsigned long long int convert_string_key(const char *str) {
    unsigned long long int result = 0;
    size_t len = strlen(str);
    // Controlla che la lunghezza della stringa sia valida (64 bit = 8 byte)
    if (len > 8) {
        fprintf(stderr, "Errore: la chiave deve essere lunga al massimo 8 caratteri\n");
        exit(EXIT_FAILURE);
    }
    // Converte ogni carattere in un byte e lo posiziona correttamente
    for (size_t i = 0; i < len; ++i) {
        result |= ((unsigned long long int)(unsigned char)str[i]) << (8 * (len -i - 1));
    }
    return result;
}