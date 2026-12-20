/**
 * @file unit_tests.c
 * @brief Unit tests for the modules shared by the client and the server.
 *
 * Run with `make unit-test`. The program exits with a non-zero status if any
 * check fails.
 */
#include "block_list.h"
#include "common.h"
#include "protocol.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        g_checks++;                                                                                \
        if (!(cond)) {                                                                             \
            g_failures++;                                                                          \
            fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                      \
        }                                                                                          \
    } while (0)

#define CHECK_STR(actual, expected)                                                                \
    do {                                                                                           \
        const char *a_ = (actual);                                                                 \
        const char *e_ = (expected);                                                               \
        g_checks++;                                                                                \
        if (a_ == NULL || strcmp(a_, e_) != 0) {                                                   \
            g_failures++;                                                                          \
            fprintf(stderr, "  FAIL %s:%d: got \"%s\", expected \"%s\"\n", __FILE__, __LINE__,     \
                    a_ ? a_ : "(null)", e_);                                                       \
        }                                                                                          \
    } while (0)

/* ------------------------------------------------------------------------ */
/* Helpers                                                                   */
/* ------------------------------------------------------------------------ */

/** Copies @p len bytes into the list (the list must be large enough). */
static void list_fill(block_list_t *list, const void *data, size_t len)
{
    const uint8_t *src = data;
    for (block_node_t *node = list->head; node != NULL && len > 0; node = node->next) {
        const size_t capacity = node->nblocks * BLOCK_SIZE;
        const size_t chunk = len < capacity ? len : capacity;
        memcpy(node->blocks, src, chunk);
        src += chunk;
        len -= chunk;
    }
}

/** Copies the padded content of the list into @p out. */
static void list_dump(const block_list_t *list, uint8_t *out)
{
    for (const block_node_t *node = list->head; node != NULL; node = node->next) {
        memcpy(out, node->blocks, node->nblocks * BLOCK_SIZE);
        out += node->nblocks * BLOCK_SIZE;
    }
}

static uint8_t *random_bytes(size_t len, unsigned seed)
{
    uint8_t *buf = malloc(len > 0 ? len : 1);
    if (buf == NULL) {
        perror("malloc");
        exit(EXIT_FAILURE);
    }
    uint32_t state = seed * 2654435761u + 1;
    for (size_t i = 0; i < len; i++) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        buf[i] = (uint8_t)state;
    }
    return buf;
}

/* ------------------------------------------------------------------------ */
/* Tests                                                                     */
/* ------------------------------------------------------------------------ */

static void test_parse_uint(void)
{
    unsigned long v = 0;
    CHECK(parse_uint("1", 1, 10, &v) && v == 1);
    CHECK(parse_uint("65535", 1, 65535, &v) && v == 65535);
    CHECK(parse_uint("007", 1, 10, &v) && v == 7);

    CHECK(!parse_uint("0", 1, 10, &v));        /* below minimum */
    CHECK(!parse_uint("65536", 1, 65535, &v)); /* above maximum */
    CHECK(!parse_uint("", 1, 10, &v));
    CHECK(!parse_uint(NULL, 1, 10, &v));
    CHECK(!parse_uint("abc", 1, 10, &v));
    CHECK(!parse_uint("3abc", 1, 10, &v)); /* accepted by the original code */
    CHECK(!parse_uint("-1", 0, 10, &v));
    CHECK(!parse_uint("+1", 0, 10, &v));
    CHECK(!parse_uint(" 1", 0, 10, &v));
    CHECK(!parse_uint("1 ", 0, 10, &v));
    CHECK(!parse_uint("99999999999999999999999", 0, (unsigned long)-1, &v));
}

static void test_parse_key(void)
{
    uint64_t k = 0;
    CHECK(parse_key("emiliano", &k) == NULL && k == UINT64_C(0x656D696C69616E6F));
    CHECK(parse_key("a", &k) == NULL && k == 0x61);
    CHECK(parse_key("12345", &k) == NULL && k == 12345);
    CHECK(parse_key("0", &k) == NULL && k == 0);
    CHECK(parse_key("18446744073709551615", &k) == NULL && k == UINT64_MAX);
    CHECK(parse_key("abc 123", &k) == NULL && k == UINT64_C(0x61626320313233));

    CHECK(parse_key("18446744073709551616", &k) != NULL); /* 2^64 */
    CHECK(parse_key("", &k) != NULL);
    CHECK(parse_key(NULL, &k) != NULL);
    CHECK(parse_key("toolongkey", &k) != NULL); /* 10 characters */
}

/** The worked example from the assignment: F = "Il mio nome e' legenda",
 *  K = "emiliano", C1 = 2C 01 49 01 00 0E 4E 01. */
static void test_assignment_example(void)
{
    const char *plaintext = "Il mio nome e' legenda";
    const size_t len = strlen(plaintext);
    CHECK(len == 22);

    uint64_t key = 0;
    CHECK(parse_key("emiliano", &key) == NULL);

    block_list_t list;
    CHECK(block_list_create(&list, len, 2) == 0);
    CHECK(list.nblocks == 3);
    CHECK(block_list_padded_size(&list) == 24);
    list_fill(&list, plaintext, len);

    unsigned used = 0;
    CHECK(block_list_xor(&list, key, 2, &used) == 0);
    CHECK(used == 2);

    uint8_t cipher[24];
    list_dump(&list, cipher);
    const uint8_t expected_c1[8] = {0x2C, 0x01, 0x49, 0x01, 0x00, 0x0E, 0x4E, 0x01};
    CHECK(memcmp(cipher, expected_c1, sizeof(expected_c1)) == 0);
    /* The padding (two zero bytes) XOR the last two key bytes gives "no". */
    CHECK(cipher[22] == 'n' && cipher[23] == 'o');

    CHECK(block_list_xor(&list, key, 2, NULL) == 0);
    uint8_t plain[24];
    list_dump(&list, plain);
    CHECK(memcmp(plain, plaintext, len) == 0);
    CHECK(plain[22] == 0 && plain[23] == 0);

    block_list_destroy(&list);
}

static void test_block_list_layout(void)
{
    block_list_t list;

    CHECK(block_list_create(&list, 0, 4) == 0);
    CHECK(list.head == NULL && list.nodes == 0 && list.nblocks == 0);
    CHECK(block_list_xor(&list, 42, 4, NULL) == 0);
    block_list_destroy(&list);

    CHECK(block_list_create(&list, 9, 4) == 0); /* 2 blocks, one per node */
    CHECK(list.nblocks == 2 && list.nodes == 2);
    block_list_destroy(&list);

    CHECK(block_list_create(&list, 64, 3) == 0); /* 8 blocks -> nodes of 3, 3, 2 */
    CHECK(list.nblocks == 8 && list.nodes == 3);
    CHECK(list.head->nblocks == 3 && list.head->next->next->nblocks == 2);
    block_list_destroy(&list);

    CHECK(block_list_create(&list, 1u << 20, 2) == 0); /* 131072 blocks, capped nodes */
    CHECK(list.nblocks == 131072 && list.nodes == 131072 / NODE_MAX_BLOCKS);
    size_t counted = 0;
    for (const block_node_t *n = list.head; n != NULL; n = n->next) {
        CHECK(n->nblocks <= NODE_MAX_BLOCKS);
        counted += n->nblocks;
    }
    CHECK(counted == list.nblocks);
    block_list_destroy(&list);
}

/** Encrypting with any number of threads must give the same ciphertext, and
 *  applying the cipher twice must give back the plaintext. */
static void test_xor_roundtrip(void)
{
    const size_t lengths[] = {1, 7, 8, 9, 1000, 3 * NODE_MAX_BLOCKS * BLOCK_SIZE + 5};
    const unsigned threads[] = {1, 2, 3, 8, 64};
    const uint64_t key = UINT64_C(0x0123456789ABCDEF);

    for (size_t li = 0; li < sizeof(lengths) / sizeof(lengths[0]); li++) {
        const size_t len = lengths[li];
        uint8_t *plain = random_bytes(len, (unsigned)li + 1);
        uint8_t *reference = NULL;

        for (size_t ti = 0; ti < sizeof(threads) / sizeof(threads[0]); ti++) {
            block_list_t list;
            CHECK(block_list_create(&list, len, threads[ti]) == 0);
            const size_t padded = (size_t)block_list_padded_size(&list);
            CHECK(padded % BLOCK_SIZE == 0 && padded >= len && padded - len < BLOCK_SIZE);
            list_fill(&list, plain, len);

            unsigned used = 0;
            CHECK(block_list_xor(&list, key, threads[ti], &used) == 0);
            CHECK(used >= 1 && used <= threads[ti]);

            uint8_t *cipher = malloc(padded);
            CHECK(cipher != NULL);
            list_dump(&list, cipher);
            if (reference == NULL) {
                reference = cipher;
            } else {
                CHECK(memcmp(reference, cipher, padded) == 0);
                free(cipher);
            }

            CHECK(block_list_xor(&list, key, threads[ti], NULL) == 0);
            uint8_t *decrypted = malloc(padded);
            CHECK(decrypted != NULL);
            list_dump(&list, decrypted);
            CHECK(memcmp(decrypted, plain, len) == 0);
            for (size_t i = len; i < padded; i++) {
                CHECK(decrypted[i] == 0);
            }
            free(decrypted);
            block_list_destroy(&list);
        }
        free(reference);
        free(plain);
    }
}

static void test_block_list_io(void)
{
    const char *text = "Hello World!"; /* 12 bytes -> 2 blocks */
    int fds[2];
    CHECK(pipe(fds) == 0);

    /* Short writes on the producer side must not matter to read_full(). */
    CHECK(write(fds[1], text, 5) == 5);
    CHECK(write(fds[1], text + 5, 7) == 7);

    block_list_t list;
    CHECK(block_list_create(&list, 12, 1) == 0);
    CHECK(block_list_read(&list, fds[0], false) == IO_OK);

    /* Padded write: 16 bytes, the last 4 are zero. */
    CHECK(block_list_write(&list, fds[1], true) == IO_OK);
    uint8_t out[16];
    CHECK(read_full(fds[0], out, sizeof(out)) == IO_OK);
    CHECK(memcmp(out, text, 12) == 0);
    CHECK(out[12] == 0 && out[13] == 0 && out[14] == 0 && out[15] == 0);

    /* Premature end of data is reported as IO_EOF. */
    CHECK(write(fds[1], "abc", 3) == 3);
    close(fds[1]);
    CHECK(block_list_read(&list, fds[0], true) == IO_EOF);
    close(fds[0]);
    block_list_destroy(&list);
}

static void test_protocol_header(void)
{
    const proto_header_t in = {
        .length = UINT64_C(0x0102030405060708),
        .key = UINT64_C(0x656D696C69616E6F),
        .name_len = 0x0A0B,
    };
    uint8_t raw[PROTO_HEADER_SIZE];
    proto_encode_header(&in, raw);
    CHECK(raw[0] == 0x01 && raw[7] == 0x08);   /* big-endian length */
    CHECK(raw[8] == 'e' && raw[15] == 'o');    /* big-endian key */
    CHECK(raw[16] == 0x0A && raw[17] == 0x0B); /* big-endian name length */

    proto_header_t out;
    proto_decode_header(raw, &out);
    CHECK(out.length == in.length && out.key == in.key && out.name_len == in.name_len);
}

static void test_filename_validation(void)
{
#define VALID(s) proto_filename_is_valid((s), strlen(s))
    CHECK(VALID("notes.txt"));
    CHECK(VALID("file with spaces.txt"));
    CHECK(VALID("..."));
    CHECK(VALID(".bashrc"));
    CHECK(!VALID(""));
    CHECK(!VALID("."));
    CHECK(!VALID(".."));
    CHECK(!VALID("../etc/passwd"));
    CHECK(!VALID("dir/file"));
    CHECK(!VALID("line\nbreak"));
    CHECK(!proto_filename_is_valid("a\0b", 3));
#undef VALID

    char name[PROTO_MAX_FILENAME + 2];
    memset(name, 'x', sizeof(name));
    CHECK(proto_filename_is_valid(name, PROTO_MAX_FILENAME));
    CHECK(!proto_filename_is_valid(name, PROTO_MAX_FILENAME + 1));
}

static void test_names(void)
{
    char *s;
    CHECK_STR(s = make_output_name("out", 42, "notes.txt", 0), "out_42_notes.txt");
    free(s);
    CHECK_STR(s = make_output_name("out", 42, "notes.txt", 1), "out_42_notes (1).txt");
    free(s);
    CHECK_STR(s = make_output_name("out", 42, "README", 2), "out_42_README (2)");
    free(s);
    CHECK_STR(s = make_output_name("out", 42, ".bashrc", 1), "out_42_.bashrc (1)");
    free(s);
    CHECK_STR(s = make_output_name("out", 42, "archive.tar.gz", 3), "out_42_archive.tar (3).gz");
    free(s);
    CHECK_STR(s = make_output_name("dir/recv", 7, "a.txt", 0), "dir/recv_7_a.txt");
    free(s);

    CHECK_STR(path_basename("a/b/c.txt"), "c.txt");
    CHECK_STR(path_basename("c.txt"), "c.txt");
    CHECK_STR(path_basename("/abs/path"), "path");
    CHECK_STR(path_basename("dir/"), "");
}

int main(void)
{
    struct {
        const char *name;
        void (*fn)(void);
    } tests[] = {
        {"parse_uint", test_parse_uint},
        {"parse_key", test_parse_key},
        {"assignment example (C1)", test_assignment_example},
        {"block list layout", test_block_list_layout},
        {"xor round trip / thread independence", test_xor_roundtrip},
        {"block list I/O", test_block_list_io},
        {"protocol header", test_protocol_header},
        {"file name validation", test_filename_validation},
        {"output names", test_names},
    };

    for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
        const int failures_before = g_failures;
        tests[i].fn();
        printf("%s %s\n", g_failures == failures_before ? "[PASS]" : "[FAIL]", tests[i].name);
    }

    printf("\n%d check(s), %d failure(s)\n", g_checks, g_failures);
    return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
