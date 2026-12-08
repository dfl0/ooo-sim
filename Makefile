CC = cc
CFLAGS = -std=c11 -g -Wall -Wextra -Wpedantic

OBJECTS = main.o cpu_driver.o cpu.o cpu_view.o file_parser.o
TESTS = tests/test_dispatch tests/test_execution

.PHONY: all clean test
all: cpu_sim

cpu_sim: $(OBJECTS)
	$(CC) $(LDFLAGS) -o $@ $(OBJECTS) $(LDLIBS)

%.o: %.c cpu.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

file_parser.o: instruction.h
cpu.o cpu_driver.o cpu_view.o: cpu_state.h instruction.h

tests/test_%: tests/test_%.c cpu.o cpu_driver.o cpu_view.o file_parser.o cpu_state.h instruction.h cpu.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. $(LDFLAGS) -o $@ $< cpu.o cpu_driver.o cpu_view.o file_parser.o $(LDLIBS)

test: $(TESTS)
	./tests/test_dispatch tests/programs/movc_rewrite.asm
	./tests/test_execution tests/programs/movc_rewrite.asm

clean:
	rm -f $(OBJECTS) cpu_sim $(TESTS)
	rm -rf cpu_sim.dSYM $(addsuffix .dSYM,$(TESTS))
