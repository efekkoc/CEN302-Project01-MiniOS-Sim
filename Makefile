ifeq ($(origin CC), default)
CC := gcc
endif
CFLAGS  := -std=c11 -Wall -Wextra -O2 -pthread -Isrc
LDFLAGS := -pthread -lm

TARGET  := minios
SRCS    := src/main.c \
           src/common.c \
           src/variant.c \
           src/sched/sched_parse.c \
           src/sched/sched_sim.c \
           src/sched/sched_output.c \
           src/sync/csem.c \
           src/sync/sync_main.c \
           src/sync/sync_counter.c \
           src/sync/sync_prodcons.c \
           src/sync/sync_philo.c \
           src/sync/sync_barber.c \
           src/deadlock/deadlock_main.c \
           src/deadlock/deadlock_bank.c \
           src/deadlock/deadlock_detect.c
OBJS    := $(SRCS:.c=.o)

.PHONY: all clean test asan tsan

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDFLAGS)

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

asan: CFLAGS := -std=c11 -Wall -Wextra -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -pthread -Isrc
asan: LDFLAGS := -fsanitize=address,undefined -pthread -lm
asan: clean $(TARGET)

tsan: CFLAGS := -std=c11 -Wall -Wextra -g -O1 -fsanitize=thread -fno-omit-frame-pointer -pthread -Isrc
tsan: LDFLAGS := -fsanitize=thread -pthread -lm
tsan: clean $(TARGET)

test: $(TARGET)
	@sh tests/run_tests.sh

clean:
	rm -f $(TARGET) $(OBJS)
