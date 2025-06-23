#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netdb.h> 
#include <bits/getopt_core.h>   //Per getopt, optarg
#include <pthread.h>
#include <sys/stat.h>
#include <math.h>
#include <signal.h>
#include <spawn.h>

#define BLOCK 8
#define CHINB 8

typedef struct _th_args_s {
    int thread_num; 
    long int len; 
    char * buffer;
    unsigned long long int key;
    int p;
} th_args_s;

static void* safe_malloc(size_t n, unsigned long line);
#define SAFEMALLOC(n) safe_malloc(n, __LINE__)

void encdec(size_t size, long n, unsigned long long int key, int p, char *buffer);

// Parametri per il client
typedef struct {
    char *input_file;           // Nome del file da cifrare
    unsigned long long key;     // Chiave a 64 bit per XOR
    int p;                      // Grado di parallelismo (numero thread)
    char *ip;                   // Indirizzo IP del server
} ClientParams;

int parse_client_args(int argc, char *argv[], ClientParams *params);

void error(const char *msg)
{
    perror(msg);
    exit(0);
}

int main(int argc, char *argv[])
{
    ClientParams params = {0};

    if (parse_clients_args(argc, argv, &params) != 0) {
        return EXIT_FAILURE;
    }

}


static void* safe_malloc(size_t n, unsigned long line) {
    void* m = malloc(n);
    if (!m)
    {
        fprintf(stderr, "[%s:%lu]Out of memory(%lu bytes)\n",
                __FILE__, line, (unsigned long)n);
        exit(EXIT_FAILURE);
    }
    return m;
}

void *thread_xor_blocks(void *ptr) {
    th_args_s *my_args;
    my_args = (th_args_s *) ptr;
    unsigned long long int * b64;
    unsigned long long int * key64;

    b64 = (unsigned long long int *) my_args->buffer;
    key64 = (unsigned long long int *) &my_args->key;

    // le seguenti hanno il solo scopo di 
    // semplificare la lettura del codice
    int blocco = 0;
    
    // per ogni j da 0 a L, ovvero un numero che e' sicuramente inferiore 
    // o uguale al numero di blocchi
    for (int j = 0; j < my_args->len; j++){
        // il blocco per il thread mp->thread_num e'    
        blocco = (my_args->thread_num + my_args->p * j);
        if (blocco >= my_args->len) {
            // se il blocco e' superiore a L esco
            break;
        }
        b64[blocco] = b64[blocco] ^ key64[0];
    }
}


// encode decode con XOR dal buffer
void encdec(size_t size, long n, unsigned long long int key, int p, char *buffer) {
    pthread_t *threads;
    int  *th_retval; // È un array di int usato per controllare se ciascun thread è stato creato correttamente
    th_args_s *th_args;
    
    // allocazione dinamica
    threads = (pthread_t *) SAFEMALLOC(sizeof(pthread_t) * p);
    th_retval = (int *) SAFEMALLOC(sizeof(int) * p);
    th_args = (th_args_s *) SAFEMALLOC(sizeof(th_args_s) * p);

    for (int i = 0; i < p; i++) {
        th_args[i].thread_num = i;
        th_args[i].len = n;
        th_args[i].buffer = buffer;
        th_args[i].key = key;
        th_args[i].p = p;
        th_retval[i] = pthread_create( &threads[i], NULL, thread_xor_blocks, (void*) &th_args[i]);
    }
    for (int i = 0; i < p; i++) {
        pthread_join(threads[i], NULL);
    }

    free(threads);
    free(th_retval);
    free(th_args);
    
}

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
