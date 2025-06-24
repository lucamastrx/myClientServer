#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <sys/stat.h>
#include <math.h>
#include <signal.h>
#include <spawn.h>

// #include <sys/wait.h>
// <spawn.h>, or <sys/select.h>

/* numero di blocchi da 64 bit
 * 100 * 8 (byte) = 800 byte
 * #define L 100
 * 64 bit sono 8 byte
 */
#define BLOCK 8

/* quanti caratteri co sono in un blocco? 
 * 8 (e' un informazione ridondante, ma ci libera dal fatto che misuriamo il blocco 
 * in byte, nel caso cambiassimo idea)
 */
#define CHINB 8

/* @brief struttura da passare ai threads contenente
 * il numero del thread `thread_num`
 * la lunghezza (size) del file originale `len`
 * il buffer contenente il test `buffer`
 * la chiave per la codifica `key`
 * e il grado di parallelismo `p`
 */
typedef struct _th_args_s {
    int thread_num; 
    long int len; 
    char * buffer;
    unsigned long long int key;
    int p;
} th_args_s;

/* @brief funzione per avere sempre una malloc sicura, in caso di errore esce con `EXIT_FAILURE`
 * e stmpa su stderr la riga che causa errore e quanto deve allocare `n`
 * @param n dimensione da allocare
 * @param line 
 * @return il puntatore alla zona di memoria allocata
 */
static void* safe_malloc(size_t n, unsigned long line);
#define SAFEMALLOC(n) safe_malloc(n, __LINE__)

/// @brief esegue la codifica o decodifica del testo contenuto nel `buffer`,
/// dividendo gli `n` blocchi tra i `p` threads e fa lo XOR con la chiave `key`
/// @param size lunghezza file input
/// @param n numero di blocchi
/// @param key chiave per la codifica
/// @param p grado di parallelismo
/// @param buffer buffer contenente il testo da codificare/decodificare
void encdec(size_t size, long n, unsigned long long int key, int p, char *buffer);