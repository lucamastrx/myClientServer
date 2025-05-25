#include "encdec.h"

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

// Trasforma, ovvero XOR del buffer con chiave
// ogni thread agisce su elementi di memoria
// separata e non sovrapposti, quindi 
// non ha bisogno di semafori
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
    int  *th_retval;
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

int main(int argc, char const *argv[]) {
    
    // CLIENT
    // input: nome file, chiave K, num thread p (e IP e num porta server)
    // da nome file trova size L, estrae contenuto in buffer
    // divide L per 64 (BLOCK) e ottiene numero di blocchi n, fa padding ultimo blocco
    // encdec: prende buffer, n, K, p : crea thread e fa xor K
    // da a server buffer codificato, L, K  
    
    // input
    unsigned long long int key = 0xDA74CEAAC9D62AD5; // 64bit in esadecimale = lungo 16
    const char *file_input = "demo_file.txt";
    const int p_client = 11;
    
    struct stat st;
    size_t size;
    long n;
    char *buffer;
    FILE* fptr;
    
    // size del file
    stat(file_input, &st);
    size = st.st_size; // L
    n = (long) ceil((double) 1.0 * size / BLOCK); // numero di blocchi
    
    // allocazione dinamica
    buffer = SAFEMALLOC(n * BLOCK);
    
    // lettura del file
    fptr = fopen(file_input, "rb");
    int butta = fread(buffer, 1, size, fptr);
    // padding
    for (int i=0; i < (n * BLOCK - size); i++) {
        buffer[size + i] = 0;
    }
    fclose(fptr);
    
    // codifica
    encdec(size, n, key, p_client, buffer);
    
    
    // SERVER
    // input: p grado parallelismo, stringa s prefisso nome output (l num connessioni e num port)
    // da client: buffer codificato, L, K
    // divide il buffer in n blocchi (n=len buffer / 64 o L/64 come per client)
    // encdec: prende buffer, n, K, p : crea thread e fa xor
    // crea file output
    const int p_server = 11;
    const char *s = "decod_";
    char *file_output; // = "decod_demo_file.txt";
    // buffer
    // len
    // key

    // decodifica
    encdec(size, n, key, p_server, buffer);

    // scrive file output
    file_output = SAFEMALLOC(strlen(s) + strlen(file_input) +1);
    file_output[0] = 0;
    strcat(file_output, s);
    strcat(file_output, file_input);

    fptr = fopen(file_output, "wb");
    fwrite(buffer, 1, size, fptr);
    
    fclose(fptr);
    
    free(buffer);
    return 0;
}

