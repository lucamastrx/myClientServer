#include <stdio.h>      // Per printf, fprintf
#include <stdlib.h>     // Per getenv, atoi, strtoull, EXIT_SUCCESS/FAILURE
#include <bits/getopt_core.h>   //Per getopt, optarg

// Struttura che rappresenta tutti i parametri necessari al server
typedef struct {
    int p;                     // Grado di parallelismo (numero thread)
    char *s;                   // Prefisso per il nome dei file di output
    int l;                     // Numero di connessioni concorrentemente gestite dal server
    int port;                  // Porta su cui è in ascolto il server
} ServerParams;

// Funzione di parsing dei parametri Server
int parse_server_args(int argc, char *argv[], ServerParams *params) {
    int opt;

    // Inizializza i valori con le variabili d'ambiente, se presenti
    params->s = getenv("PREFIX_OUTPUT_FILE");
    
    char *env_p = getenv("P");
    char *env_l = getenv("L");
    char *env_port = getenv("PORT");

    if (env_p) params->p = atoi(env_p);
    if (env_l) params->l = atoi(env_l);
    if (env_port) params->port = atoi(env_port);

    // getopt: -p parallelismo, -s prefisso_file, -l connessioni, -t porta
    while ((opt = getopt(argc, argv, "p:s:l:t:")) != -1) {
        switch (opt) {
            case 'p':
                params->p = atoi(optarg);
                break;
            case 's':
                params->s = optarg;
                break;
            case 'l':
                params->l = atoi(optarg);
                break;
            case 't':
                params->port = atoi(optarg);
                break;
            default:
                fprintf(stderr, "Usage: %s -p parallelismo, -s prefisso_file, -l connessioni, -t porta\n", argv[0]);
                return -1;
        }
    }

    // Verifica che i parametri richiesti siano tutti presenti
    if (params->p == 0 || !params->s || params->l == 0 || params->port == 0) {
        fprintf(stderr, "Missing parameters. Provide via command-line or environment.\n");
        return -1;
    }

    return 0;
}