/* A simple server in the internet domain using TCP
   The port number is passed as an argument */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h> 
#include <sys/socket.h>
#include <netinet/in.h>

void error(const char *msg)
{
    perror(msg);
    exit(1);
}

int main(int argc, char *argv[])
{
    int sockfd, newsockfd, portno;              // sockfd is the file descriptor for the socket, newsockfd is the file descriptor for the accepted connection
                                                // portno is the port number on which the server will listen for connections 
    socklen_t clilen;                           // clilen stores the size of the address of the client. This is needed for the accept system call
    char buffer[256];
    struct sockaddr_in serv_addr, cli_addr;     // sockaddr_in is a structure containing an internet address
    int n;                                      // n is used to store the number of bytes read or written   

    // Check if the port number is provided as a command line argument
    if (argc < 2) {
        fprintf(stderr,"ERROR, no port provided\n");
        exit(1);
    }

    // Create a socket using the socket system call
    sockfd = socket(AF_INET, SOCK_STREAM, 0);

    if (sockfd < 0) 
        error("ERROR opening socket");

    // Initialize the serv_addr structure to zero: bzero() sets the values in a buffer(uses the address) to zero, gived the size of the buffer.
    bzero((char *) &serv_addr, sizeof(serv_addr));
        
    portno = atoi(argv[1]);                     // Convert the port number from a string to an integer


    serv_addr.sin_family = AF_INET;             // Set the address family to Internet. Always set it to the symbolic constant AF_INET
    serv_addr.sin_addr.s_addr = INADDR_ANY;     // indicare su quali interfacce di rete il server deve "ascoltare" le connessioni. For server code. INADDR_ANY is a special address that means "any address". It allows the server to accept connections from any IP address.    
    serv_addr.sin_port = htons(portno);         // Contain the port number. It is necessary to convert this to network byte order using the function htons(). (converts a port number in host byte order to a port number in network byte order)
     
    // Bind the socket to the address and port number specified in serv_addr
    // The bind() system call associates the socket with the address and port number specified in serv_addr
    if (bind(sockfd, (struct sockaddr *) &serv_addr,    // bind() system call binds a socket to an address, in this case the address of the current host and port number on which the server will run
            sizeof(serv_addr)) < 0)                     // It takes three arguments, the socket file descriptor, the address to which is bound, and the size of the address to which it is bound. The second argument is a pointer to a structure of type sockaddr, but what is passed in is a structure of type sockaddr_in, and so this must be cast to the correct type
            error("ERROR on binding");

    listen(sockfd,5); // The listen() system call marks the socket as a passive socket, which means it will be used to accept incoming connections. The second argument specifies the maximum number of pending connections that can be queued up before the server starts rejecting new connections.
                      // Prepara il socket a ricevere connessioni in entrata, mettendolo in modalità "ascolto". Fino a quel momento, il socket è solo definito ma non in ascolto.
    
    clilen = sizeof(cli_addr);

    // accept() returns a new file descriptor, and all communication on this connection should be done using the new file descriptor.
    newsockfd = accept(sockfd,                          // accept() system call causes the PROCESS TO BLOCK UNTIL A CLIENT CONNECTS TO THE SERVER. 
                (struct sockaddr *) &cli_addr,          // It wakes up the process when a connection from a client has been successfully established.
                &clilen);                               // The second argument is a reference pointer to the address of the client on the other end of the connection, and the third argument is the size of this structure.

    if (newsockfd < 0) 
        error("ERROR on accept");


    // *** NOTE: we would only get to this point AFTER a CLIENT has successfully CONNECTED to our server. ***

    bzero(buffer,256); // Clear the buffer by setting all bytes to zero. This is important to ensure that we do not read any garbage data from the buffer.

    // Read data from the client
    // The read() system call reads data from the socket into the buffer. It returns the number of bytes read.
    n = read(newsockfd,buffer,255); // It will read either the total number of characters in the socket or 255, whichever is less.
    // Note also that the read() will block until there is something for it to read in the socket, i.e. after the client has executed a write()

    if (n < 0) 
        error("ERROR reading from socket");

    printf("Here is the message: %s\n",buffer);

    n = write(newsockfd,"I got your message",18);

    if (n < 0) 
        error("ERROR writing to socket");

    close(newsockfd);
    close(sockfd);
    return 0; 
}

