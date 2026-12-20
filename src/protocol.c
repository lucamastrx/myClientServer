/**
 * @file protocol.c
 * @brief Serialisation and validation helpers for the wire format.
 */
#include "protocol.h"

#include "common.h"

void proto_encode_header(const proto_header_t *header, uint8_t out[PROTO_HEADER_SIZE])
{
    store_be64(out, header->length);
    store_be64(out + 8, header->key);
    store_be16(out + 16, header->name_len);
}

void proto_decode_header(const uint8_t in[PROTO_HEADER_SIZE], proto_header_t *header)
{
    header->length = load_be64(in);
    header->key = load_be64(in + 8);
    header->name_len = load_be16(in + 16);
}

bool proto_filename_is_valid(const char *name, size_t len)
{
    if (name == NULL || len == 0 || len > PROTO_MAX_FILENAME) {
        return false;
    }
    if ((len == 1 && name[0] == '.') || (len == 2 && name[0] == '.' && name[1] == '.')) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        const unsigned char c = (unsigned char)name[i];
        if (c == '/' || c < 0x20 || c == 0x7F) {
            return false;
        }
    }
    return true;
}
