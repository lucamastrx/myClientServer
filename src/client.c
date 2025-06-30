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

static void* safe_malloc(size_t n, unsigned long line);
#define SAFEMALLOC(n) safe_malloc(n, __LINE__)

int encdec(size_t size, long n, unsigned long long int key, int p, char *buffer);

const char* get_filename(const char *path);

int parse_client_args(int argc, char *argv[], ClientParams *params);

unsigned long long int convert_string_key(const char *str);

int receive_ack(int sockfd, char *ack_out, size_t ack_size);

void error(const char *msg)
{
    perror(msg);
    fprintf(stderr, ""RESET"\n");
    
    exit(EXIT_FAILURE);
}

int main(int argc, char *argv[])
{
    ClientParams params = {0};

    if (parse_client_args(argc, argv, &params) != 0) {
        return EXIT_FAILURE;
    }
    
    const char *file_input = params.input_file;
    int p = params.p;
    unsigned long long int key = params.key;
    struct stat st;
    size_t size;
    long b; // numero blocchi
    char *buffer;
    FILE* fptr = NULL;

    // size del file
    stat(file_input, &st);
    size = st.st_size; // L
    b = (long) ceil((double) 1.0 * size / BLOCK); // numero di blocchi
    buffer = SAFEMALLOC(b * BLOCK);

    // lettura del file
    fptr = fopen(file_input, "rb");
    if (fptr == NULL) {
        free(buffer);
        fprintf(stderr, BOLD RED "Error opening file: %s"RESET"\n", file_input);
        exit(EXIT_FAILURE);
    }
    int bytes_read = fread(buffer, 1, size, fptr);
    if (bytes_read != size) {
        free(buffer);
        fclose(fptr);
        fprintf(stderr, BOLD RED"Error reading file" RESET"\n");
        exit(EXIT_FAILURE);
    }
    // padding
    for (int i=0; i < (b * BLOCK - size); i++) {
        buffer[size + i] = 0;
    }
    fclose(fptr);

    // signal
    sigset_t set;               // insieme di segnali da bloccare 
    sigemptyset(&set);
    sigaddset(&set, SIGINT);    // aggiunge segnale al set
    sigaddset(&set, SIGALRM);
    sigaddset(&set, SIGUSR1);
    sigaddset(&set, SIGUSR2);
    sigaddset(&set, SIGTERM);
    

    int sockfd, portno, n;                  // sockfd is the file descriptor for the socket, newsockfd is the file descriptor for the accepted connection
                                            // portno is the port number on which the server will listen for connections 
                                            // n is used to store the number of bytes read or written

    portno = params.port;
    struct sockaddr_in serv_addr;               // serv_addr will contain the address of the server to which we want to connect. It is of type struct sockaddr_in.

    struct hostent *server;                     // server is a pointer to a structure of type hostent. 
    /* This structure is defined in the header file netdb.h as follows:
     struct hostent {
            char *h_name;        // official name of the host
            char **h_aliases;    // alias list: A zero terminated array of alternate names for the host.
            int h_addrtype;      // host address type: The type of address being returned; currently always AF_INET.
            int h_length;        // length, in bytes, of the address
            char **h_addr_list;  // list of addresses from name server: A pointer to a list of network addresses for the named host.  
                                        Host addresses are returned in network byte order
        }; */

    
    // Create a socket using the socket system call
    sockfd = socket(AF_INET, SOCK_STREAM, 0);
    
    if (sockfd < 0) {
        free(buffer);
        error(BOLD RED"ERROR opening socket");
    }
    printf(GREEN "Socket created successfully."RESET"\n");

    /*The variable argv[1] contains the name of a host on the Internet, es cs.sapienza.edu 
       The function: struct hostent *gethostbyname(char *name)
       Takes such a name as an argument and returns a pointer to a hostent containing information about that host.
       The field char *h_addr contains the IP address.
       If the host name is not found, it returns NULL.*/
    server = gethostbyname(params.ip);

    if (server == NULL) {                           // If this structure is NULL, the system could not locate a host with this name
        free(buffer);
        close(sockfd);
        fprintf(stderr,BOLD RED"ERROR, no such host"RESET"\n");
        exit(EXIT_FAILURE);
    }

    // Initialize the serv_addr structure to zero: bzero() sets the values in a buffer(uses the address) to zero, gived the size of the buffer.
    bzero((char *) &serv_addr, sizeof(serv_addr));

    // Those lines of code sets the fields in serv_add
    serv_addr.sin_family = AF_INET;                 // Set the address family to Internet. Always set it to the symbolic constant AF_INET
    bcopy((char *)server->h_addr_list[0],           // However, because the field server->h_addr is a character string, we use the function:
         (char *)&serv_addr.sin_addr.s_addr,        // void bcopy(char *s1, char *s2, int length)
         server->h_length);                         // which copies length bytes from s1 to s2. (Copies the address of the server into the serv_addr structure)
    serv_addr.sin_port = htons(portno);             // Contain the port number

    if (connect(sockfd,(struct sockaddr *) &serv_addr,sizeof(serv_addr)) < 0) {      // NOTE: The connect() function is a blocking call, meaning it will wait until the connection is established or an error occurs.
        free(buffer);
        close(sockfd);
        error(BOLD RED"ERROR connecting to server");
    }
    printf("Connected to server at "MAGENTA"%s:%d"RESET" successfully.\n", params.ip, portno);

    sigprocmask(SIG_BLOCK, &set, NULL); // blocca i segnali in set

    // codifica
    if (encdec(size, b, key, p, buffer) != 0) {
        close(sockfd);
        free(buffer);
        fprintf(stderr, BOLD RED"ERROR encoding/decoding file"RESET"\n");
        exit(EXIT_FAILURE);
    }
    printf(GREEN"File encoded successfully."RESET"\n");

    uint64_t L = (uint64_t)size;
    uint64_t K = (uint64_t)key;

    uint64_t header[2] = {L, K};

    // sleep(30);  // Attende 30 secondi // RIGA PER TESTARE LE CONNESSIONI CONCORRENTI NEL SERVER (non toccare)

    // Manda header al server
    n = write(sockfd, header, sizeof(header));      
    if (n < 0) {
        free(buffer);
        close(sockfd);
        error(BOLD RED"ERROR sending header to socket");
    }
    printf("Header sent to server: size="MAGENTA"%zu"RESET", key="MAGENTA"%lu"RESET"\n", L, K);

    // Ottiene il nome del file senza path
    const char* file_input_no_path = get_filename(file_input); // ottiene il nome del file senza path
    if (file_input_no_path == NULL) {
        fprintf(stderr, BOLD RED"Error: could not extract filename from path."RESET"\n");
        close(sockfd);
        free(buffer);
        exit(EXIT_FAILURE);
    }

    // Manda il nome del file al server
    n = write(sockfd, file_input_no_path, 255); 
    if (n < 0) {
        free(buffer);
        close(sockfd);
        error(BOLD RED"ERROR sending file name to socket");
    }
    printf("File name sent to server: "MAGENTA"%s"RESET"\n", file_input_no_path);

    // Manda il file al server
    n = write(sockfd, buffer, b * BLOCK);         
    if (n < 0) {
        free(buffer);
        close(sockfd);
        error(BOLD RED"ERROR writing to socket");
    }
    printf(GREEN"File sent to server."RESET"\n");
    free(buffer); // Libera il buffer dopo l'invio
    // sblocca 
    sigprocmask(SIG_UNBLOCK, &set, NULL);

    // riceve ack dal server
    char ack[4];
    n = receive_ack(sockfd, ack, sizeof(ack));
    if (n < 0)  {
        close(sockfd);
        perror(BOLD RED"ERROR reading from socket"); 
        fprintf(stderr, ""RESET"\n");
        exit(EXIT_FAILURE);
    } else {printf("Ack from server: "BOLD YELLOW"%s"RESET"\n", ack);}
    close(sockfd);
    
    // Controlla se l'ack è corretto
    if (strcmp(ack, "200") != 0) {
        fprintf(stderr, BOLD RED"Error: server did not acknowledge the file transfer correctly."RESET"\n");
        exit(EXIT_FAILURE);
    } else if (strcmp(ack, "200") == 0) {
        printf("File transfer acknowledged successfully.\n");
        exit(EXIT_SUCCESS);
    }
    return 0;
}


static void* safe_malloc(size_t n, unsigned long line) {
    void* m = malloc(n);
    if (!m)
    {
        fprintf(stderr, BOLD RED"[%s:%lu]Out of memory(%lu bytes)"RESET"\n",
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
int encdec(size_t size, long n, unsigned long long int key, int p, char *buffer) {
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
        if (th_retval[i] != 0) {
            fprintf(stderr, BOLD RED"Error creating thread %d: %s"RESET"\n", i, strerror(th_retval[i]));
            free(threads);
            free(th_retval);
            free(th_args);
            return -1;
        }
    }
    for (int i = 0; i < p; i++) {
        int ret = pthread_join(threads[i], NULL);
        if (ret != 0) {
            fprintf(stderr, BOLD RED"Error in pthread_join for thread %d: %s"RESET"\n", i, strerror(ret));
            free(threads);
            free(th_retval);
            free(th_args);
            return -1;
        }
    }

    free(threads);
    free(th_retval);
    free(th_args);

    return 0;
}

// Funzione di parsing dei parametri Client
int parse_client_args(int argc, char *argv[], ClientParams *params) {
    int opt;

    // Variabili della presenza o meno dei parametri
    int p_provided = 0;          // Variabile che indica se esiste il parametro di parallelismo
    int key_provided = 0;        // Variabile che indica se esiste il parametro della chiave
    int port_provided = 0;       // Variabile che indica se esiste il parametro della porta

    // Inizializza i valori con le variabili d'ambiente, se presenti
    params->input_file = getenv("INPUT_FILE");
    params->ip = getenv("SERVER_IP");
    
    char *env_key = getenv("KEY");
    char *env_p = getenv("P");
    char *env_port = getenv("PORT");

    
    if (env_key) {
        params->key = convert_string_key(env_key); 
        key_provided = 1;
    }
    if (env_p) {
        params->p = atoi(env_p);                     //atoi converte una stringa in un intero
        p_provided = 1;
    }
    if (env_port) {
        params->port = atoi(env_port);
        port_provided = 1;
    }

    // getopt: -f file, -k key, -p parallelismo, -a address
    while ((opt = getopt(argc, argv, "f:k:p:a:t:")) != -1) {
        switch (opt) {
            case 'f':
                params->input_file = optarg;
                break;
            case 'k':
                params->key = convert_string_key(optarg);
                key_provided = 1;
                break;
            case 'p':
                params->p = atoi(optarg);
                p_provided = 1;
                break;
            case 'a':
                params->ip = optarg;
                break;
            case 't':
                params->port = atoi(optarg);
                port_provided = 1;
                break;
            default:
                fprintf(stderr, BOLD RED"Usage: %s -f input_file -k key -p parallelism -a ip_address -t port"RESET"\n", argv[0]);
                return -1;
        }
    }

    // Verifica che i parametri richiesti siano tutti presenti
    if (!params->input_file || !params->ip || !key_provided || !p_provided || !port_provided) {
        fprintf(stderr, BOLD RED"Missing parameterss. Provide via command-line or environment\nUsage: %s -f input_file -k key -p parallelism -a ip_address -t port"RESET"\n", argv[0]);
        return -1;
    }

    // Verifica che la porta sia compresa tra 1 e 65535
    if (params->port < 1 || params->port > 65535) {
        fprintf(stderr, BOLD RED"Error: port must be between 1 and 65535"RESET"\n");
        return -1;
    }

    // Verifica che il grado di parallelismo sia maggiore di 0
    if (params->p <= 0) {
        fprintf (stderr, BOLD RED"Error: parallelism must be greater than 0"RESET"\n");
        return -1;
    }

    return 0;
}

// Converte una stringa in un intero lungo senza segno (unsigned long long int)
unsigned long long int convert_string_key(const char *str) {
    unsigned long long int result = 0;

    size_t len = strlen(str);
    int start = -1;
    // 0 e' un numero, 1 e' una stringa
    int number = 0; 
    char *nuovastr;

    // is number dopo un numero indefinito di spazi
    // in start conservo il primo digit
    for (int i=0; i < len; i++) {
        if (isspace(str[i])) {
            continue;
        }
        if (!isdigit(str[i])) {
            start = -1;
            number = 1;
            break;
        }
        if (isdigit(str[i])){
            start = i;
            break;
        }
    }
    
    // potrebbe essere un numero
    if (start >= 0) {
        for (int i=start; i < len; i++) {
            if (!isdigit(str[i])) {
                // non e' un numero
                number = 1;
            }
        }
    }
    
    // DA COMMENTARE NEL CASO SI VOGLIANO CHIAVI SOLO STRINGHE ---------------------
    if (number == 0) {
        result = strtoull(str, NULL, 10);
        if (result <= MAX64) {
            return result; 
        }
        // errore e uscita
        fprintf(stderr,BOLD RED "Error: the key, if number, must be a 64 bit decimal"RESET"\n");
        exit(EXIT_FAILURE);
    }
    // -----------------------------------------------------------------------------
    
    // Altrimenti e' una stringa con al max 8 byte
    // Controlla che la lunghezza della stringa sia valida (64 bit = 8 byte)
    if (len > 8) {
        fprintf(stderr, BOLD RED "Error: the key, if string, must not exceed 64 bit"RESET"\n");
        exit(EXIT_FAILURE);
    }
    // Converte ogni carattere in un byte e lo posiziona correttamente
    for (size_t i = 0; i < len; ++i) {
        result |= ((unsigned long long int)(unsigned char)str[i]) << (8 * (len -i - 1));
    }

    return result;
}

int receive_ack(int sockfd, char *ack_out, size_t ack_size) {
    bzero(ack_out, ack_size);  // azzera il buffer
    int n = read(sockfd, ack_out, ack_size - 1);  // leggiamo fino a ack_size-1 per riservare spazio per '\0'
    return n;
}

const char* get_filename(const char *path) {
    const char *slash = strrchr(path, '/'); // Cerca l'ultima slash
    if (slash) {
        return slash + 1; // Restituisce il carattere dopo l'ultima slash
    } else {
        return path; // Nessuna slash trovata, l'intera stringa è il nome
    }
}
