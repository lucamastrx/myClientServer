CC = gcc
CFLAGS = -lpthread -lm
OFLAGS = -O2
DFLAGS = -ggdb -O0

all: encdec debug
# Nota: PHONY significa che è una rule e non un target
.PHONY: all clean

server: server.c
	$(CC) $(DFLAGS) -o server server.c $(CFLAGS)

client: client.c
	$(CC) $(DFLAGS) -o client client.c $(CFLAGS)

decod_demo_file.txt: server
	@./server

test: prefixtest.txt demo_file.txt
	@diff -ql prefixtest.txt demo_file.txt

clean:
	/bin/rm -f prefixtest.txt server client