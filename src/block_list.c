/**
 * @file block_list.c
 * @brief Linked list of 64-bit blocks and multi-threaded XOR cipher.
 */
#include "block_list.h"

#include "common.h"

#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

int block_list_create(block_list_t *list, uint64_t length, unsigned parallelism)
{
    memset(list, 0, sizeof(*list));
    list->length = length;
    if (length == 0) {
        return 0;
    }

    const uint64_t nblocks64 = length / BLOCK_SIZE + (length % BLOCK_SIZE != 0 ? 1 : 0);
    if (nblocks64 > SIZE_MAX / BLOCK_SIZE) {
        errno = EOVERFLOW;
        return -1;
    }
    const size_t nblocks = (size_t)nblocks64;

    if (parallelism == 0) {
        parallelism = 1;
    }
    size_t per_node = (nblocks + parallelism - 1) / parallelism;
    if (per_node > NODE_MAX_BLOCKS) {
        per_node = NODE_MAX_BLOCKS;
    }

    block_node_t **tail = &list->head;
    size_t remaining = nblocks;
    while (remaining > 0) {
        const size_t count = remaining < per_node ? remaining : per_node;
        /* calloc() zero-fills the blocks, which also provides the padding of
         * the last block. */
        block_node_t *node = calloc(1, sizeof(block_node_t) + count * sizeof(uint64_t));
        if (node == NULL) {
            const int saved_errno = errno;
            block_list_destroy(list);
            errno = saved_errno;
            return -1;
        }
        node->nblocks = count;
        *tail = node;
        tail = &node->next;
        list->nodes++;
        remaining -= count;
    }
    list->nblocks = nblocks;
    return 0;
}

void block_list_destroy(block_list_t *list)
{
    block_node_t *node = list->head;
    while (node != NULL) {
        block_node_t *next = node->next;
        free(node);
        node = next;
    }
    memset(list, 0, sizeof(*list));
}

uint64_t block_list_padded_size(const block_list_t *list)
{
    return (uint64_t)list->nblocks * BLOCK_SIZE;
}

io_status_t block_list_read(block_list_t *list, int fd, bool padded)
{
    uint64_t remaining = padded ? block_list_padded_size(list) : list->length;
    for (block_node_t *node = list->head; node != NULL && remaining > 0; node = node->next) {
        const size_t capacity = node->nblocks * BLOCK_SIZE;
        const size_t chunk = remaining < capacity ? (size_t)remaining : capacity;
        const io_status_t status = read_full(fd, node->blocks, chunk);
        if (status != IO_OK) {
            return status;
        }
        remaining -= chunk;
    }
    return IO_OK;
}

io_status_t block_list_write(const block_list_t *list, int fd, bool padded)
{
    uint64_t remaining = padded ? block_list_padded_size(list) : list->length;
    for (const block_node_t *node = list->head; node != NULL && remaining > 0; node = node->next) {
        const size_t capacity = node->nblocks * BLOCK_SIZE;
        const size_t chunk = remaining < capacity ? (size_t)remaining : capacity;
        const io_status_t status = write_full(fd, node->blocks, chunk);
        if (status != IO_OK) {
            return status;
        }
        remaining -= chunk;
    }
    return IO_OK;
}

/* ------------------------------------------------------------------------ */
/* Parallel XOR                                                              */
/* ------------------------------------------------------------------------ */

/** State shared by the worker threads. */
typedef struct {
    pthread_mutex_t lock; /**< Protects `next`. */
    block_node_t *next;   /**< Next node to be processed (shared cursor). */
    uint64_t key_pattern; /**< Key laid out in memory in big-endian order. */
} xor_job_t;

/** Atomically takes the next node to process, or NULL when the work is done. */
static block_node_t *take_next_node(xor_job_t *job)
{
    pthread_mutex_lock(&job->lock);
    block_node_t *node = job->next;
    if (node != NULL) {
        job->next = node->next;
    }
    pthread_mutex_unlock(&job->lock);
    return node;
}

static void *xor_worker(void *arg)
{
    xor_job_t *job = arg;
    block_node_t *node;
    while ((node = take_next_node(job)) != NULL) {
        /* The node is owned exclusively by this thread: no locking needed. */
        for (size_t i = 0; i < node->nblocks; i++) {
            node->blocks[i] ^= job->key_pattern;
        }
    }
    return NULL;
}

int block_list_xor(block_list_t *list, uint64_t key, unsigned max_threads, unsigned *threads_used)
{
    if (threads_used != NULL) {
        *threads_used = 0;
    }
    if (list->nodes == 0) {
        return 0;
    }

    unsigned nthreads = max_threads == 0 ? 1 : max_threads;
    if (nthreads > list->nodes) {
        nthreads = (unsigned)list->nodes;
    }

    xor_job_t job;
    job.next = list->head;
    /* Store the key as big-endian bytes and reinterpret them as a native
     * integer: XORing a block with it XORs byte i of the block with byte i of
     * the key, regardless of the CPU endianness. */
    uint8_t key_bytes[BLOCK_SIZE];
    store_be64(key_bytes, key);
    memcpy(&job.key_pattern, key_bytes, sizeof(job.key_pattern));

    int rc = pthread_mutex_init(&job.lock, NULL);
    if (rc != 0) {
        errno = rc;
        return -1;
    }

    pthread_t *threads = malloc(nthreads * sizeof(*threads));
    if (threads == NULL) {
        pthread_mutex_destroy(&job.lock);
        return -1;
    }

    unsigned started = 0;
    int create_error = 0;
    for (; started < nthreads; started++) {
        create_error = pthread_create(&threads[started], NULL, xor_worker, &job);
        if (create_error != 0) {
            /* The threads already running will process all the nodes. */
            break;
        }
    }

    int result = 0;
    int saved_errno = 0;
    if (started == 0) {
        result = -1;
        saved_errno = create_error;
    }
    for (unsigned i = 0; i < started; i++) {
        rc = pthread_join(threads[i], NULL);
        if (rc != 0) {
            result = -1;
            saved_errno = rc;
        }
    }

    free(threads);
    pthread_mutex_destroy(&job.lock);

    if (threads_used != NULL) {
        *threads_used = started;
    }
    if (result != 0) {
        errno = saved_errno;
    }
    return result;
}
