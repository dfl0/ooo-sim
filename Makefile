CC = cc
CFLAGS = -std=c11 -g -Wall -Wextra -Wpedantic

OBJECTS = main.o cpu_driver.o cpu.o cpu_view.o file_parser.o isa.o checkpoint.o predictor.o
TESTS = tests/test_dispatch tests/test_execution tests/test_parser tests/test_checkpoint tests/test_branches tests/test_memory tests/test_prediction tests/test_lsq_execution

.PHONY: all clean test
all: cpu_sim

cpu_sim: $(OBJECTS)
	$(CC) $(LDFLAGS) -o $@ $(OBJECTS) $(LDLIBS)

%.o: %.c cpu.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

file_parser.o: instruction.h
isa.o: isa.h instruction.h
cpu.o cpu_driver.o cpu_view.o checkpoint.o predictor.o: cpu_state.h instruction.h isa.h

tests/test_parser: tests/test_parser.c file_parser.o instruction.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. $(LDFLAGS) -o $@ $< file_parser.o $(LDLIBS)

tests/test_%: tests/test_%.c cpu.o cpu_driver.o cpu_view.o file_parser.o isa.o checkpoint.o predictor.o cpu_state.h instruction.h isa.h cpu.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. $(LDFLAGS) -o $@ $< cpu.o cpu_driver.o cpu_view.o file_parser.o isa.o checkpoint.o predictor.o $(LDLIBS)

test: $(TESTS)
	./tests/test_dispatch tests/programs/movc_rewrite.asm tests/programs/memory_addresses.asm
	./tests/test_execution tests/programs/movc_rewrite.asm tests/programs/addl_dependency.asm tests/programs/int_dependencies.asm tests/programs/mul_dependencies.asm
	./tests/test_parser tests/programs/all_opcodes.asm
	./tests/test_checkpoint tests/programs/movc_rewrite.asm
	./tests/test_branches tests/programs/branches.asm
	./tests/test_memory tests/programs/movc_rewrite.asm tests/data/values.csv tests/data/bad_values.csv
	./tests/test_prediction tests/programs/bis_limit.asm tests/programs/calls.asm tests/programs/deep_calls.asm tests/programs/loop.asm
	./tests/test_lsq_execution tests/programs/memory_execution.asm

clean:
	rm -f $(OBJECTS) cpu_sim $(TESTS)
	rm -rf cpu_sim.dSYM $(addsuffix .dSYM,$(TESTS))
