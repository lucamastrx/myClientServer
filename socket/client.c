#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netdb.h>  // defines the structure hostent

void error(const char *msg)
{
    perror(msg);
    exit(0);
}

int main(int argc, char *argv[])
{
    int sockfd, portno, n;                      // sockfd is the file descriptor for the socket, newsockfd is the file descriptor for the accepted connection
                                                // portno is the port number on which the server will listen for connections 
                                                // n is used to store the number of bytes read or written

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

    char buffer[256];
    if (argc < 3) {
       fprintf(stderr,"usage %s hostname port\n", argv[0]);
       exit(0);
    }
    portno = atoi(argv[2]);

    // Create a socket using the socket system call
    sockfd = socket(AF_INET, SOCK_STREAM, 0);

    if (sockfd < 0) 
        error("ERROR opening socket");


    /*The variable argv[1] contains the name of a host on the Internet, es cs.sapienza.edu 
       The function: struct hostent *gethostbyname(char *name)
       Takes such a name as an argument and returns a pointer to a hostent containing information about that host.
       The field char *h_addr contains the IP address.
       If the host name is not found, it returns NULL.*/
    server = gethostbyname(argv[1]);            

    if (server == NULL) {                       // If this structure is NULL, the system could not locate a host with this name
        fprintf(stderr,"ERROR, no such host\n");
        exit(0);
    }

    // Initialize the serv_addr structure to zero: bzero() sets the values in a buffer(uses the address) to zero, gived the size of the buffer.
    bzero((char *) &serv_addr, sizeof(serv_addr));

    // Those lines of code sets the fields in serv_add
    serv_addr.sin_family = AF_INET;                 // Set the address family to Internet. Always set it to the symbolic constant AF_INET
    bcopy((char *)server->h_addr_list[0],           // However, because the field server->h_addr is a character string, we use the function:
         (char *)&serv_addr.sin_addr.s_addr,        // void bcopy(char *s1, char *s2, int length)
         server->h_length);                         // which copies length bytes from s1 to s2. (Copies the address of the server into the serv_addr structure)
    serv_addr.sin_port = htons(portno);             // Contain the port number
    

    /* The connect() function is called by the client to establish a connection to the server. 
    It takes three arguments, 
        the socket file descriptor, 
        the address of the host to which it wants to connect (including the port number), 
        and the size of this address. */
    if (connect(sockfd,(struct sockaddr *) &serv_addr,sizeof(serv_addr)) < 0)       // NOTE: The connect() function is a blocking call, meaning it will wait until the connection is established or an error occurs.
        error("ERROR connecting");


    // The remaining code should be fairly clear.     
    printf("Please enter the message: ");           // It prompts the user to enter a message,
    bzero(buffer,256);
    fgets(buffer,255,stdin);                        // uses fgets to read the message from stdin, 
    n = write(sockfd,buffer,strlen(buffer));        // writes the message to the socket, 
    if (n < 0) 
         error("ERROR writing to socket");
    bzero(buffer,256);
    n = read(sockfd,buffer,255);                    // reads the reply from the socket, 
    if (n < 0) 
         error("ERROR reading from socket");
    printf("%s\n",buffer);                          // and displays this reply on the screen (stout).
    close(sockfd);
    return 0;
}
