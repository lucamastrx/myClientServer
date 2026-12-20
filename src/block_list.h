/**
 * @file block_list.h
 * @brief Dynamically allocated linked list of 64-bit blocks and the
 *        multi-threaded XOR cipher that operates on it.
 *
 * A message of L bytes is split into n = ceil(L / 8) blocks of 64 bits. The
 * blocks are stored in a singly linked list of nodes (chunks); every node
 * owns a contiguous array of blocks. The last block is zero-padded.
 *
 * Encryption and decryption are the same operation (Ci = Bi XOR K and
 * Bi = Ci XOR K) and are performed by block_list_xor() with up to p threads.
 */
#ifndef MCS_BLOCK_LIST_H
#define MCS_BLOCK_LIST_H

#include "common.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Size of a block in bytes (64 bits). */
#define BLOCK_SIZE 8

/** Maximum number of blocks stored in a single node (64 KiB of data). */
#define NODE_MAX_BLOCKS 8192

/** @brief A node of the list: a contiguous run of blocks. */
typedef struct block_node {
    struct block_node *next; /**< Next node, or NULL for the last one. */
    size_t nblocks;          /**< Number of blocks stored in this node. */
    uint64_t blocks[];       /**< The blocks (flexible array member). */
} block_node_t;

/** @brief The whole message, split into nodes. */
typedef struct {
    block_node_t *head; /**< First node, NULL if the message is empty. */
    size_t nodes;       /**< Number of nodes in the list. */
    size_t nblocks;     /**< Total number of blocks: ceil(length / 8). */
    uint64_t length;    /**< Length of the message in bytes (without padding). */
} block_list_t;

/**
 * @brief Allocates a zero-filled list able to hold @p length bytes.
 *
 * The node size is chosen so that the list has at least @p parallelism nodes
 * whenever possible (so every thread gets some work), without exceeding
 * NODE_MAX_BLOCKS blocks per node.
 *
 * @return 0 on success, -1 if memory allocation fails (errno is set).
 */
int block_list_create(block_list_t *list, uint64_t length, unsigned parallelism);

/** @brief Frees every node of the list. Safe to call on an empty list. */
void block_list_destroy(block_list_t *list);

/** @brief Number of bytes occupied by the blocks, padding included. */
uint64_t block_list_padded_size(const block_list_t *list);

/**
 * @brief Fills the list with data read from @p fd.
 *
 * @param padded If true, reads 8 * nblocks bytes (padding included, as sent on
 *               the network); otherwise reads exactly `length` bytes.
 * @return IO_OK, IO_EOF (premature end of data) or IO_ERROR (see errno).
 */
io_status_t block_list_read(block_list_t *list, int fd, bool padded);

/**
 * @brief Writes the content of the list to @p fd.
 *
 * @param padded If true, writes 8 * nblocks bytes (padding included);
 *               otherwise writes exactly `length` bytes.
 * @return IO_OK or IO_ERROR (see errno).
 */
io_status_t block_list_write(const block_list_t *list, int fd, bool padded);

/**
 * @brief XORs every block with @p key using up to @p max_threads threads.
 *
 * The key is applied byte by byte in big-endian order: the most significant
 * byte of the key is XORed with the first byte of each block. The result is
 * therefore the same on little- and big-endian machines.
 *
 * Worker threads take nodes from a shared cursor protected by a mutex, so
 * every node is processed by exactly one thread and no data race is possible.
 *
 * @param threads_used If not NULL, receives the number of threads started.
 * @return 0 on success, -1 on failure (errno is set).
 */
int block_list_xor(block_list_t *list, uint64_t key, unsigned max_threads, unsigned *threads_used);

#endif /* MCS_BLOCK_LIST_H */
