/**
 * @file protocol.h
 * @brief Wire format shared by the client and the server.
 *
 * Client -> server (all integers are unsigned, big-endian):
 *
 * | Offset | Size        | Field                                           |
 * |--------|-------------|-------------------------------------------------|
 * | 0      | 8           | L: length of the original file in bytes         |
 * | 8      | 8           | K: 64-bit XOR key                               |
 * | 16     | 2           | N: length of the file name (1..255)             |
 * | 18     | N           | File name (no path, no terminating NUL)         |
 * | 18 + N | 8 * ceil(L/8) | Ciphertext C1 C2 ... Cn (last block padded)   |
 *
 * Server -> client: a 3-byte ASCII status code (see ACK_* below).
 */
#ifndef MCS_PROTOCOL_H
#define MCS_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Size of the fixed part of the request header, in bytes. */
#define PROTO_HEADER_SIZE 18

/** Maximum length of the file name sent by the client. */
#define PROTO_MAX_FILENAME 255

/** Largest file accepted by the server (it is kept in memory): 1 GiB. */
#define PROTO_MAX_FILE_SIZE (UINT64_C(1) << 30)

/** Length of the acknowledgement sent by the server. */
#define PROTO_ACK_SIZE 3

#define ACK_OK           "200" /**< Message received and decrypted. */
#define ACK_BAD_REQUEST  "400" /**< Invalid header or file name. */
#define ACK_SERVER_ERROR "500" /**< The server could not process the message. */

/** @brief Fixed-size part of a request. */
typedef struct {
    uint64_t length;   /**< L: size of the original file in bytes. */
    uint64_t key;      /**< K: XOR key. */
    uint16_t name_len; /**< Length of the file name that follows the header. */
} proto_header_t;

/** @brief Serialises @p header into @p out (big-endian). */
void proto_encode_header(const proto_header_t *header, uint8_t out[PROTO_HEADER_SIZE]);

/** @brief Deserialises a header received from the network. */
void proto_decode_header(const uint8_t in[PROTO_HEADER_SIZE], proto_header_t *header);

/**
 * @brief Checks that a file name is safe to use on the server.
 *
 * A valid name is 1..PROTO_MAX_FILENAME bytes long, contains no '/', no NUL
 * and no control characters, and is neither "." nor "..". This prevents a
 * client from writing outside the server's output directory.
 */
bool proto_filename_is_valid(const char *name, size_t len);

#endif /* MCS_PROTOCOL_H */
