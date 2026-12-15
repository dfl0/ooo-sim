# Random-program checker

Runs thousands of random programs on the simulator and compares the final
registers, flags, memory and retired count with a simple interpreter.

```console
tools/fuzz/run.sh                    # Project 2
tools/fuzz/run.sh <project 1 folder> # also a Project 1 simulator
```

A working Project 1 simulator can be passed as a second reference. The same
programs run on it, adjusted for its ISA differences.

- `fuzz.py`: program generator, interpreter and comparison
- `check.c`: runs the simulator and checks for leaked registers and checkpoints each cycle
- `run.sh`: builds and runs everything

Programs cover branches, loops, calls nested past the return stack, loads,
stores and bad code on wrong paths. Cycle timing is covered by `tests/`.
