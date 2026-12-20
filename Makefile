# Build:          make
# Run the tests:  make test
# Debug build:    make clean && make DEBUG=1
# Sanitizers:     make clean && make SANITIZE=address,undefined test
#                 make clean && make SANITIZE=thread test
# Strict build:   make WERROR=1

CC      ?= cc
CFLAGS  ?= -O2 -g

CPPFLAGS += -D_XOPEN_SOURCE=700 -MMD -MP
CFLAGS   += -std=c11 -pthread \
            -Wall -Wextra -Wpedantic -Wshadow -Wformat=2 \
            -Wstrict-prototypes -Wmissing-prototypes -Wvla
LDFLAGS  += -pthread

ifeq ($(DEBUG),1)
CFLAGS   += -O0 -g3
endif
ifeq ($(WERROR),1)
CFLAGS   += -Werror
endif
ifneq ($(SANITIZE),)
CFLAGS   += -fsanitize=$(SANITIZE) -fno-omit-frame-pointer -fno-sanitize-recover=all
LDFLAGS  += -fsanitize=$(SANITIZE)
endif

SRC_DIR   := src
TEST_DIR  := tests
BUILD_DIR := build
BIN_DIR   := bin

LIB_SRCS  := $(SRC_DIR)/common.c $(SRC_DIR)/protocol.c $(SRC_DIR)/block_list.c
LIB_OBJS  := $(LIB_SRCS:$(SRC_DIR)/%.c=$(BUILD_DIR)/%.o)

CLIENT    := $(BIN_DIR)/client
SERVER    := $(BIN_DIR)/server
UNIT      := $(BIN_DIR)/unit_tests

.PHONY: all test unit-test integration-test format clean

all: $(CLIENT) $(SERVER)

$(CLIENT): $(BUILD_DIR)/client.o $(LIB_OBJS) | $(BIN_DIR)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(SERVER): $(BUILD_DIR)/server.o $(LIB_OBJS) | $(BIN_DIR)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(UNIT): $(BUILD_DIR)/unit_tests.o $(LIB_OBJS) | $(BIN_DIR)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(BUILD_DIR)/unit_tests.o: $(TEST_DIR)/unit_tests.c | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -I$(SRC_DIR) $(CFLAGS) -c -o $@ $<

$(BUILD_DIR) $(BIN_DIR):
	mkdir -p $@

test: unit-test integration-test

unit-test: $(UNIT)
	./$(UNIT)

integration-test: $(CLIENT) $(SERVER)
	bash $(TEST_DIR)/integration_tests.sh $(BIN_DIR)

format:
	clang-format -i $(SRC_DIR)/*.c $(SRC_DIR)/*.h $(TEST_DIR)/*.c

clean:
	rm -rf $(BUILD_DIR) $(BIN_DIR)

-include $(wildcard $(BUILD_DIR)/*.d)
