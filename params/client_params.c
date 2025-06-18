#include <stdio.h>      // Per printf, fprintf
#include <stdlib.h>     // Per getenv, atoi, strtoull, EXIT_SUCCESS/FAILURE
#include <bits/getopt_core.h>   //Per getopt, optarg

// Struttura che rappresenta tutti i parametri necessari al client
typedef struct {
    char *input_file;           // Nome del file da cifrare
    unsigned long long int key;    // Chiave K a 64 bit per XOR
    int p;                     // Grado di parallelismo (numero thread)
    char *ip;                  // Indirizzo IP del server
} ClientParams;

// Funzione di parsing dei parametri Client
int parse_client_args(int argc, char *argv[], ClientParams *params) {
    int opt;

    // Inizializza i valori con le variabili d'ambiente, se presenti
    params->input_file = getenv("INPUT_FILE");
    params->ip = getenv("SERVER_IP");
    
    char *env_key = getenv("KEY");
    char *env_p = getenv("P");

    if (env_key) params->key = strtoull(env_key, NULL, 10); //strtoull serve per convertire una stringa in un unsigned long long int
    if (env_p) params->p = atoi(env_p);                     //atoi converte una stringa in un intero

    // getopt: -f file, -k key, -p parallelismo, -a address
    while ((opt = getopt(argc, argv, "f:k:p:a:")) != -1) {
        switch (opt) {
            case 'f':
                params->input_file = optarg;
                break;
            case 'k':
                params->key = strtoull(optarg, NULL, 10);
                break;
            case 'p':
                params->p = atoi(optarg);
                break;
            case 'a':
                params->ip = optarg;
                break;
            default:
                fprintf(stderr, "Usage: %s -f input_file -k key -p parallelism -a ip_address\n", argv[0]);
                return -1;
        }
    }

    // Verifica che i parametri richiesti siano tutti presenti
    if (!params->input_file || !params->ip || params->key == 0 || params->p == 0) {
        //fprintf(stderr, "Missing parameters. Provide via command-line or environment.\n");
        perror("Missing parameters. Provide via command-line or environment");
        return -1;
    }

    return 0;
}
