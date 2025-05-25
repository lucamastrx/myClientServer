CC = gcc
CFLAGS = -lpthread -lm
OFLAGS = -O2
DFLAGS = -ggdb -O0

all: encdec debug
# Nota: PHONY significa che è una rule e non un target
.PHONY: all clean

debug: encdec.c encdec.h
	$(CC) $(DFLAGS) -o debug encdec.c encdec.h $(CFLAGS)

encdec: encdec.c encdec.h
	$(CC) $(OFLAGS) -o encdec encdec.c encdec.h $(CFLAGS)

decod_demo_file.txt: encdec
	@./encdec

test: decod_demo_file.txt demo_file.txt
	@diff -ql decod_demo_file.txt demo_file.txt

clean:
	/bin/rm -f decod_demo_file.txt encdec debug