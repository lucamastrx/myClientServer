#include "server.h"


void error(const char *msg) {
    perror(msg);
    fprintf(stderr, ""RESET"\n");
    exit(EXIT_FAILURE);
}

// DICHIARAZIONI GLOBALI
sem_t *sem;                                     // semaforo per gestire il numero di connessioni concorrenti
int max_connections = 1;                        // numero massimo di connessioni concorrenti gestite dal server

int main(int argc, char *argv[]) {
    struct sigaction sa;
    sa.sa_handler = sigchld_handler;            // specifica che quando arriva SIGCHLD, il sistema deve chiamare la funzione sigchld_handler()
    sigemptyset(&sa.sa_mask);                   // Inizializza a "vuota" la maschera dei segnali da bloccare durante l’esecuzione dell’handler. Nessun altro segnale sarà bloccato mentre viene eseguito l'handler
    sa.sa_flags = SA_RESTART;                   // riavvia le syscall interrotte da segnali. Fa in modo che se un read(), accept(), ecc. viene interrotto da SIGCHLD, venga automaticamente riavviato invece di fallire con EINTR

    if (sigaction(SIGCHLD, &sa, NULL) == -1) {  // Registra questa azione per il segnale SIGCHLD
        error(BOLD RED"ERROR sigaction");
    }

    ServerParams params = {0};

    if (parse_server_args(argc, argv, &params) != 0) {
        return EXIT_FAILURE;                                             
    }

    // Inizializza il semaforo per gestire il numero di connessioni concorrenti
    max_connections = params.l;                                          // Numero massimo di connessioni concorrenti gestite dal server (fornito come parametro in input)
    // semaforo in memoria condivisa anonima
    sem = mmap(NULL, sizeof(sem_t), PROT_READ | PROT_WRITE,              // alloca memoria condivisa anonima (senza file) per il semaforo
               MAP_SHARED | MAP_ANONYMOUS, -1, 0);                  
    if (sem == MAP_FAILED) {
        error(BOLD RED"ERROR mmap");
    }

    if (sem_init(sem, 1, max_connections) == -1) {                       // inizializza con max_connections disponibili
        error(BOLD RED"sem_init");                                               // 1: significa che il semaforo è condiviso tra processi
    }

    // preparazione segnali che poi verranno bloccati
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGINT);
    sigaddset(&set, SIGALRM);
    sigaddset(&set, SIGUSR1);
    sigaddset(&set, SIGUSR2);
    sigaddset(&set, SIGTERM);

    int sockfd, newsockfd, portno, n, pid, p;           // sockfd is the file descriptor for the socket, newsockfd is the file descriptor for the accepted connection
    socklen_t clilen;                                   // clilen stores the size of the address of the client. This is needed for the accept system call
    struct sockaddr_in serv_addr, cli_addr;             // sockaddr_in is a structure containing an internet address
    long b;
    size_t size;
    unsigned long long int key;
    void *buffer;
    char *s;
    char file_name_from_client[256] = {0}; 
    FILE* fptr = NULL; // File pointer for the file to be written

    // Create a socket using the socket system call
    sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) {
        sem_destroy(sem);               // libera le risorse interne al semaforo
        munmap(sem, sizeof(sem_t));     // dealloca la memoria condivisa anonima
        error(BOLD RED"ERROR opening socket");
    }
    printf(GREEN "Socket created successfully.\n" RESET);
    // Set the socket options to allow reuse of the address
    // This is useful if the server is restarted quickly after a crash or shutdown, allowing it
    int opt = 1;
    setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    
    // Initialize the serv_addr structure to zero: bzero() sets the values in a buffer(uses the address) to zero, gived the size of the buffer.
    bzero((char *) &serv_addr, sizeof(serv_addr));
    
    s = params.s;
    p = params.p;
    portno = params.port;
    serv_addr.sin_family = AF_INET;                     // Set the address family to Internet. Always set it to the symbolic constant AF_INET
    serv_addr.sin_addr.s_addr = INADDR_ANY;             // indicare su quali interfacce di rete il server deve "ascoltare" le connessioni. For server code. INADDR_ANY is a special address that means "any address". It allows the server to accept connections from any IP address.
    serv_addr.sin_port = htons(portno);                 // Contain the port number. It is necessary to convert this to network byte order using the function htons(). (converts a port number in host byte order to a port number in network byte order)


    // Bind the socket to the address and port number specified in serv_addr
    // The bind() system call associates the socket with the address and port number specified in serv_addr
    if (bind(sockfd, (struct sockaddr *) &serv_addr,    // bind() system call binds a socket to an address, in this case the address of the current host and port number on which the server will run
            sizeof(serv_addr)) < 0) {                     // It takes three arguments, the socket file descriptor, the address to which is bound, and the size of the address to which it is bound. The second argument is a pointer to a structure of type sockaddr, but what is passed in is a structure of type sockaddr_in, and so this must be cast to the correct type
        close(sockfd);
        sem_destroy(sem);                               // libera le risorse interne al semaforo
        munmap(sem, sizeof(sem_t));                     // dealloca la memoria condivisa anonima
        error(BOLD RED"ERROR on binding");
    }
    printf("Socket bound to port %d successfully.\n", portno);

    // The listen() system call marks the socket as a passive socket, which means it will be used to accept incoming connections. The second argument specifies the maximum number of pending connections that can be queued up before the server starts rejecting new connections.
    listen(sockfd,10);                                  // Prepara il socket a ricevere connessioni in entrata, mettendolo in modalità "ascolto". Fino a quel momento, il socket è solo definito ma non in ascolto.
    printf("Server is listening on port " MAGENTA "%d" RESET ".\n", portno);

    clilen = sizeof(cli_addr);

    while (1) {
        // Wait for a client to connect to the server
        sem_wait(sem);                                  // Attende che ci sia un posto libero nel semaforo, ovvero che un processo figlio abbia terminato e abbia liberato un posto.

        // accept() returns a new file descriptor, and all communication on this connection should be done using the new file descriptor.
        newsockfd = accept(sockfd,                      // accept() system call causes the PROCESS TO BLOCK UNTIL A CLIENT CONNECTS TO THE SERVER.
            (struct sockaddr *) &cli_addr, &clilen);    // It wakes up the process when a connection from a client has been successfully established.
                                                        // The second argument is a reference pointer to the address of the client on the other end of the connection, and the third argument is the size of this structure.
        if (newsockfd < 0) {
            sem_post(sem);                              // rilascia il posto se fallisce
            perror(BOLD RED"ERROR on accept");
            continue;                                   // Continua il ciclo per accettare nuove connessioni          
        }                                
        printf("\n" GREEN "Connection accepted " RESET "from client.\n");

        pid = fork();                                   // After a connection is established, call fork() to create a new process to handle the connection
        if (pid != 0) {                                
            printf("Forked process with PID: "BLUE"%d"RESET"\n", pid);
        }

        if (pid < 0) {
            sem_post(sem);                              // rilascia il posto se fallisce
            error(BOLD RED"ERROR on fork");
        }
        if (pid == 0)  {                                // The child process will handle the current connection
            printf("Child process handling connection.\n");
            close(sockfd);                              // The child process closes sockfd 

            uint64_t header[2];

            // read the header from the socket using the new socket file descriptor
            n = read(newsockfd, header, 16);
            if (n < 0) {
                close(newsockfd);
                error(BOLD RED"ERROR receiving header from socket");
            }
            printf("Received header\nReceived key: " MAGENTA "%llu" RESET "\n", (unsigned long long) header[1]);
            size = (size_t)header[0];
            key = (unsigned long long) header[1];

            // read the file name from the socket
            n = read(newsockfd, file_name_from_client, 255);
            if (n < 0) {
                close(newsockfd);
                error(BOLD RED"ERROR receiving file name from socket");
            }
            printf("Received file name from client: " MAGENTA "%s" RESET "\n", file_name_from_client);

            b = (long) ceil((double) 1.0 * size / BLOCK);
            buffer = SAFEMALLOC((b * BLOCK));

            // Read the file from the socket
            n = read(newsockfd, buffer, (b*BLOCK));
            if (n < 0) {
                close(newsockfd);
                free(buffer);
                error(BOLD RED"ERROR receiving file from socket");
            }
            printf("Received file of size: " MAGENTA "%zu bytes" RESET "\n", size);

            // blocca i segnali in set
            sigprocmask(SIG_BLOCK, &set, NULL);
            if( encdec(size, b, key, p, buffer) != 0 ) {
                close(newsockfd);
                free(buffer);
                fprintf(stderr, BOLD RED "ERROR encoding/decoding file" RESET "\n");
                exit(EXIT_FAILURE);
            }
            printf(GREEN "File decoded successfully." RESET "\n");

            // manda l'ack al client 
            n = send_ack(newsockfd, "200"); 
            if (n < 0) {                                                                 // DOVREBBE ESSERE COSI per chiudere memoria
                perror(BOLD RED"ERROR sending acknowledgment to client");
                close(newsockfd);
                free(buffer);
                exit(EXIT_FAILURE);
            }

            // The child process closes newsockfd, which is the file descriptor for the accepted connection. 
            close(newsockfd);                          

            // Crea il nome del file di output
            // Il nome del file di output sarà nella forma: s_pid_file_name_from_client
            char str_pid[20];
            pid_t pid = getpid();

            int snp = snprintf(str_pid, sizeof(str_pid), "%d", pid);
            if (snp<0) {
                free(buffer);
                fprintf(stderr, BOLD RED "snprintf ha fallito"RESET"\n");
                exit(EXIT_FAILURE);
            }
            if ((size_t)snp >= sizeof(str_pid)) {
                free(buffer);
                fprintf(stderr, BOLD RED"Errore: il PID è troppo lungo per il buffer."RESET"\n");
                exit(EXIT_FAILURE);
            }
            size_t len = strlen(s) + strlen(str_pid) + strlen(file_name_from_client) + 3; // 2 underscore + '\0'

            char file_output[len];

            int written = snprintf(file_output, len, "%s_%s_%s", s, str_pid, file_name_from_client);
            if (written < 0 || written >= len) {
                free(buffer);
                fprintf(stderr, BOLD RED"Errore nella formattazione della stringa o buffer troppo piccolo."RESET"\n");
                exit(EXIT_FAILURE);
            }


            // Controlla se il file esiste già, se sì genera un nuovo nome di file
            if (access(file_output, F_OK) == 0) { 
                char *temp = new_filename(file_output, 1);
                
                if (strlen(file_output) >= sizeof(file_output)) {
                    free(buffer);
                    free(temp);
                    fprintf(stderr, BOLD RED"Errore: il nome del file è troppo lungo."RESET"\n");
                    exit(EXIT_FAILURE);
                }

                strcpy(file_output, temp); // Copia il nuovo nome di file
                free(temp); // Libera la memoria allocata da new_filename 
            }

            fptr = fopen(file_output, "wb");
            if (fptr == NULL) {
                free(buffer);
                fprintf(stderr, BOLD RED"Errore nell'apertura del file in scrittura" RESET"\n");
                exit(EXIT_FAILURE);
            }
            size_t byte_written = fwrite(buffer, 1, size, fptr);
            if (byte_written != size) {
                fclose(fptr);
                free(buffer);
                fprintf(stderr, BOLD RED"Errore nella scrittura del file" RESET"\n");
                exit(EXIT_FAILURE);
            }
    
            fclose(fptr);

            // sblocca signal
            sigprocmask(SIG_BLOCK, &set, NULL);
    
            free(buffer);
            printf("Child process "BLUE"(PID %d) "RESET"executed and terminated successfully by parent "BLUE"(PID %d)"RESET".\n", getpid(), getppid());
            exit(EXIT_SUCCESS);                // When the two processes have completed their conversation this process simply exits.
        }
        else close(newsockfd);      // The parent process closes newsockfd and continue to listen for new connections
    }                               // Because all of this code is in an infinite loop, it will return to the accept statement to wait for the next connection.
    // Il server non dovrebbe mai arrivare qui, ma se lo fa, chiude il socket e libera le risorse
    close(sockfd);
    sem_destroy(sem);               // libera le risorse interne al semaforo
    munmap(sem, sizeof(sem_t));     // dealloca la memoria condivisa anonima
    return 0;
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
            fprintf(stderr, BOLD RED"Errore nella creazione del thread %d: %s"RESET"\n", i, strerror(th_retval[i]));
            free(threads);
            free(th_retval);
            free(th_args);
            return -1;
        }
    }
    for (int i = 0; i < p; i++) {
        int ret = pthread_join(threads[i], NULL);
        if (ret != 0) {
            fprintf(stderr, BOLD RED"Errore in pthread_join per il thread %d: %s"RESET"\n", i, strerror(ret));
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

// Funzione di parsing dei parametri Server
int parse_server_args(int argc, char *argv[], ServerParams *params) {
    int opt;

    // Variabili della presenza o meno dei parametri
    int p_provided = 0;          // Variabile che indica se esiste il parametro di parallelismo
    int l_provided = 0;          // Variabile che indica se esiste il parametro della chiave
    int port_provided = 0;       // Variabile che indica se esiste il parametro della porta

    // Inizializza i valori con le variabili d'ambiente, se presenti
    params->s = getenv("PREFIX_OUTPUT_FILE");
    
    char *env_p = getenv("P");
    char *env_l = getenv("L");
    char *env_port = getenv("PORT");

    if (env_p) {
        if (!is_positive_integer(env_p)) { 
            fprintf(stderr, BOLD RED"Error: the parallelism parameter (P) must be a positive integer"RESET"\n");
            return -1;
        }
        params->p = atoi(env_p);
        p_provided = 1;
    }
    if (env_l) {
        if (!is_positive_integer(env_l)) { 
            fprintf(stderr, BOLD RED"Error: the connections parameter (L) must be a positive integer"RESET"\n");
            return -1;
        }
        params->l = atoi(env_l);
        l_provided = 1;
    }
    if (env_port) {
        if (!is_positive_integer(env_port)) { 
            fprintf(stderr, BOLD RED"Error: the port parameter (PORT) must be a positive integer"RESET"\n");
            return -1;
        }
        params->port = atoi(env_port);
        port_provided = 1;
    }

    // getopt: -p parallelismo, -s prefisso_file, -l connessioni, -t porta
    while ((opt = getopt(argc, argv, "p:s:l:t:")) != -1) {
        switch (opt) {
            case 'p':
                if (!is_positive_integer(optarg)) { 
                    fprintf(stderr, BOLD RED"Error: the parallelism parameter (P) must be a positive integer"RESET"\n");
                    return -1;
                }
                params->p = atoi(optarg);
                p_provided = 1; // Indica che il parametro di parallelismo è stato fornito
                break;
            case 's':
                params->s = optarg;
                break;
            case 'l':
                if (!is_positive_integer(optarg)) {
                    fprintf(stderr, BOLD RED"Error: the connections parameter (L) must be a positive integer"RESET"\n");
                    return -1;
                }
                params->l = atoi(optarg);
                l_provided = 1; // Indica che il parametro di connessioni è stato fornito
                break;
            case 't':
                if (!is_positive_integer(optarg)) {
                    fprintf(stderr, BOLD RED"Error: the port parameter (PORT) must be a positive integer"RESET"\n");
                    return -1;
                }
                params->port = atoi(optarg);
                port_provided = 1; // Indica che il parametro di porta è stato fornito
                break;
            default:
                fprintf(stderr, BOLD RED"Usage: %s -p parallelism, -s prefix_file, -l connections, -t port"RESET"\n", argv[0]);
                return -1;
        }
    }

    // Verifica che i parametri richiesti siano tutti presenti
    if (!p_provided || !params->s || !l_provided || !port_provided) {
        fprintf(stderr, BOLD RED"Missing parameters. Provide via command-line or environment\nUsage: %s -p parallelism, -s prefix_file, -l connections, -t port"RESET"\n", argv[0]);
        return -1;
    }

    // Verifica che la porta sia compresa tra 1 e 65535
    if (params->port < 1 || params->port > 65535) {
        fprintf(stderr, BOLD RED"Error: port must be between 1 and 65535"RESET"\n");
        return -1;
    }

    // Verifica che il grado di parallelismo sia maggiore di 0
    if (params->p <= 0) {
        fprintf(stderr, BOLD RED"Error: parallelism must be greater than 0"RESET"\n");
        return -1;
    }

    return 0;
}

// Funzione per verificare se una stringa rappresenta un intero positivo
bool is_positive_integer(const char *str) {
    // Controlla se la stringa è vuota
    if (str == NULL || *str == '\0') {
        return false;
    }
    // Controlla se tutti i caratteri sono cifre
    for (int i = 0; str[i] != '\0'; i++) {
        if (!isdigit(str[i])) {
            return false;
        }
        return true;
    }

    // Converte la stringa in un intero e verifica che sia positivo
    long value = strtol(str, NULL, 10);
    return (value > 0);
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

void sigchld_handler(int sig) {
    (void)sig;      // evita warning
    int status;
    pid_t pid;
    // pulire i processi zombie senza bloccare.         // Ricicla tutti i figli morti.         
    while ((pid = waitpid(-1, &status, WNOHANG)) > 0) { // WNOHANG evita che il processo si blocchi in attesa di un figlio
                                                        // waitpid -1 "aspetta qualunque figlio"
                                                        // while è necessario perché potrebbero morire più figli insieme.
        sem_post(sem);  // libera un posto nel semaforo. indica che una nuova connessione può essere accettata.                                         
    }
}                                            

int send_ack(int sockfd, char* msg) {
    if (strlen(msg) > 256) {
        fprintf(stderr, BOLD RED"Message too long. Max length is 256 characters."RESET"\n");
        return -1;
    }
    // Function to send acknowledgment
    int n = write(sockfd, msg, strlen(msg));
    return n;
} 

char* new_filename(const char *str_suffix, int n) {
    const char *dot = strrchr(str_suffix, '.'); // cerca l'ultima occorrenza di '.'

    char base[256];
    char suffix[64];
    char filename[512];

    if (dot) {
        // caso base: il file ha un'estensione
        size_t base_len = dot - str_suffix;
        strncpy(base, str_suffix, base_len);
        base[base_len] = '\0'; // terminatore di stringa

        size_t suffix_len = strlen(dot + 1);
        strncpy(suffix, dot + 1, suffix_len);
        suffix[suffix_len] = '\0';

        // Crea il nome: base (n).suffix
        snprintf(filename, sizeof(filename), "%s (%d).%s", base, n, suffix);
    } else {
        // caso senza estensione
        snprintf(filename, sizeof(filename), "%s (%d)", str_suffix, n);
    }

    if (access(filename, F_OK) == 0) {
        return new_filename(str_suffix, n + 1);
    } else {
        return strdup(filename); // Restituisce una copia dinamica del nome del file
    }
}
