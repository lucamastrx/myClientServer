#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h> 
#include <sys/socket.h>
#include <netinet/in.h>
#include <bits/getopt_core.h>   //Per getopt, optarg
#include <pthread.h>
#include <sys/stat.h>
#include <math.h>
#include <signal.h>
#include <spawn.h>
#include <bits/sigaction.h> // da togliere

// Struttura che rappresenta tutti i parametri necessari al server
typedef struct {
    int p;                     // Grado di parallelismo (numero thread)
    char *s;                   // Prefisso per il nome dei file di output
    int l;                     // Numero di connessioni concorrentemente gestite dal server
    int port;                  // Porta su cui è in ascolto il server
} ServerParams;

int parse_server_args(int argc, char *argv[], ServerParams *params);

void error(const char *msg)
{
    perror(msg);
    exit(1);
}

int main(int argc, char *argv[])
{
    ServerParams params = {0};

    if (parse_server_args(argc, argv, &params) != 0) {
        return EXIT_FAILURE;
    }
    printf("p: %d\n", params.p);
    printf("t: %d\n", params.port);

    int sockfd, newsockfd, portno, pid;
    socklen_t clilen;
    struct sockaddr_in serv_addr, cli_addr;
    
    sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) 
    error("ERROR opening socket");
    
    // Initialize the serv_addr structure to zero: bzero() sets the values in a buffer(uses the address) to zero, gived the size of the buffer.
    bzero((char *) &serv_addr, sizeof(serv_addr));
    
    portno = params.port;
    serv_addr.sin_family = AF_INET; // Set the address family to Internet. Always set it to the symbolic constant AF_INET
    serv_addr.sin_addr.s_addr = INADDR_ANY; // indicare su quali interfacce di rete il server deve "ascoltare" le connessioni. For server code. INADDR_ANY is a special address that means "any address". It allows the server to accept connections from any IP address.
    serv_addr.sin_port = htons(portno); // Contain the port number. It is necessary to convert this to network byte order using the function htons(). (converts a port number in host byte order to a port number in network byte order)

    if (bind(sockfd, (struct sockaddr *) &serv_addr,
            sizeof(serv_addr)) < 0) 
            error("ERROR on binding");

    listen(sockfd,5);

    clilen = sizeof(cli_addr);

    while (1) {
        newsockfd = accept(sockfd, 
            (struct sockaddr *) &cli_addr, &clilen);
        if (newsockfd < 0) 
            error("ERROR on accept");

        pid = fork();               // After a connection is established, call fork() to create a new process to handle the connection
        
        if (pid < 0)
            error("ERROR on fork");
        if (pid == 0)  {            // The child process will handle the current connection
            close(sockfd);          // The child process will close sockfd and call dostuff(), 
            dostuff(newsockfd);     // passing the new socket file descriptor as an argument. 
            
            exit(0);                // When the two processes have completed their conversation (indicated by dostuff() returning) this process simply exits.
        }
        else close(newsockfd);      // The parent process closes newsockfd and continue to listen for new connections
    }                               // Because all of this code is in an infinite loop, it will return to the accept statement to wait for the next connection.

    close(sockfd);
    return 0; /* we never get here */
}


// PARAMS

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
        fprintf(stderr, "Usage: %s -p parallelismo, -s prefisso_file, -l connessioni, -t porta\n", argv[0]);
        return -1;
    }

    return 0;
}