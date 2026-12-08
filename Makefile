CC = cc
CFLAGS = -std=c11 -g -Wall -Wextra -Wpedantic

OBJECTS = main.o cpu_driver.o cpu.o cpu_view.o file_parser.o
.PHONY: all clean
all: cpu_sim

cpu_sim: $(OBJECTS)
	$(CC) $(LDFLAGS) -o $@ $(OBJECTS) $(LDLIBS)

%.o: %.c cpu.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

file_parser.o: instruction.h
cpu.o cpu_driver.o cpu_view.o: cpu_state.h instruction.h

clean:
	rm -f $(OBJECTS) cpu_sim
	rm -rf cpu_sim.dSYM
