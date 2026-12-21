################################################################
#
# rdoom-tge: DOOM: The Gallery Experience for Raspberry DOOM (tge.c says
# how; README.md). Needs a C compiler and zlib.
#
################################################################

CC		?= cc
CFLAGS		?= -O2
O		?= build
SRCS		:= tge.c tge_map.c tge_iwad.c wadout.c json.c zipread.c sha256.c webm2ogg.c png.c art.c

all: $(O)/rdoom-tge

$(O)/rdoom-tge: $(SRCS) *.h
	mkdir -p $(O)
	$(CC) $(CFLAGS) -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter \
		$(SRCS) -o $@ -lz -lm

clean:
	rm -rf $(O)

.PHONY: all clean
