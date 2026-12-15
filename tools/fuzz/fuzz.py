#!/usr/bin/env python3
"""Check the simulator against a simple interpreter on random programs.

Each program runs two ways: on the simulator, through the check program,
which also checks the free lists and checkpoints every cycle, and on
interpret() below, which runs one instruction at a time with no pipeline,
renaming or prediction. The final registers, flags, first 10 memory words
and number of instructions retired must match.

With --p1, the same programs also run on the Project 1 simulator. It
computes CMP as second - first, has no RET or DIV, and spells XOR as
EX-OR, so its copies use JUMP Rx,#0 for RET Rx and EX-OR for XOR,
programs with DIV are left out, and its results are compared with the
interpreter run with its CMP direction.
"""

import argparse
import os
import random
import re
import subprocess
import sys

CODE_BASE = 4000
DATA_WORDS = 1000
CHECKED_WORDS = 10
FLAG_Z, FLAG_N, FLAG_P = 1, 2, 4
MAX_INSTRUCTIONS = 6000
P1_CYCLES = 200000

TAKEN = {
    "BZ": lambda flags: flags == FLAG_Z,
    "BNZ": lambda flags: flags != FLAG_Z,
    "BN": lambda flags: flags == FLAG_N,
    "BNN": lambda flags: flags != FLAG_N,
    "BP": lambda flags: flags == FLAG_P,
    "BNP": lambda flags: flags != FLAG_P,
    "BLE": lambda flags: flags in (FLAG_P, FLAG_Z),
}

ARITHMETIC = {
    "ADD": lambda a, b: a + b,
    "ADDL": lambda a, b: a + b,
    "SUB": lambda a, b: a - b,
    "SUBL": lambda a, b: a - b,
    "MUL": lambda a, b: a * b,
    "AND": lambda a, b: a & b,
    "OR": lambda a, b: a | b,
    "XOR": lambda a, b: a ^ b,
}


class Skip(Exception):
    """The program can't be compared, for example because it reaches an error."""


# ---------------------------------------------------------------- interpreter

def wrap(value):
    """Wrap to a signed 32-bit value, like the simulator's int."""
    return (value + 2**31) % 2**32 - 2**31


def parse(line):
    opcode, _, operands = line.partition(" ")
    return opcode, [int(operand[1:]) for operand in operands.split(",")] if operands else []


def read(registers, number):
    if registers[number] is None:
        raise Skip("reads a register that was never written")
    return registers[number]


def word_index(address):
    if address < 0 or address % 4 or address // 4 >= DATA_WORDS:
        raise Skip("uses a bad data address")
    return address // 4


def jump_index(address, length):
    if address < CODE_BASE or address % 4 or (address - CODE_BASE) // 4 >= length:
        raise Skip("jumps outside the program")
    return (address - CODE_BASE) // 4


def interpret(lines, cmp_first_minus_second=True):
    """Return (instructions retired, registers, flags, memory) at HALT."""
    registers = [None] * 32
    memory = [0] * DATA_WORDS
    flags = None
    index = 0
    for retired in range(1, MAX_INSTRUCTIONS + 1):
        if not 0 <= index < len(lines):
            raise Skip("runs off the program")
        opcode, args = parse(lines[index])
        next_index = index + 1
        result = None

        if opcode == "HALT":
            return retired, registers, flags, memory[:CHECKED_WORDS]
        elif opcode == "NOP":
            pass
        elif opcode in TAKEN:
            if flags is None:
                raise Skip("branches before any flags are set")
            if TAKEN[opcode](flags):
                next_index = index + args[0] // 4
        elif opcode == "JUMP":
            next_index = jump_index(read(registers, args[0]) + args[1], len(lines))
        elif opcode == "RET":
            next_index = jump_index(read(registers, args[0]), len(lines))
        elif opcode == "JALR":
            next_index = jump_index(read(registers, args[1]) + args[2], len(lines))
            registers[args[0]] = CODE_BASE + 4 * index + 4
        elif opcode == "MOVC":
            registers[args[0]] = args[1]
        elif opcode in ("LOAD", "LDR"):
            offset = args[2] if opcode == "LOAD" else read(registers, args[2])
            registers[args[0]] = memory[word_index(read(registers, args[1]) + offset)]
        elif opcode in ("STORE", "STR"):
            offset = args[2] if opcode == "STORE" else read(registers, args[2])
            memory[word_index(read(registers, args[1]) + offset)] = read(registers, args[0])
        elif opcode in ("CMP", "CML"):
            left = read(registers, args[0])
            right = read(registers, args[1]) if opcode == "CMP" else args[1]
            if not cmp_first_minus_second:
                left, right = right, left
            result = (left > right) - (left < right)
        elif opcode in ARITHMETIC:
            left = read(registers, args[1])
            right = args[2] if opcode in ("ADDL", "SUBL") else read(registers, args[2])
            result = wrap(ARITHMETIC[opcode](left, right))
            registers[args[0]] = result
        else:
            raise Skip(f"{opcode} is not checked")

        if result is not None:
            flags = FLAG_Z if result == 0 else FLAG_N if result < 0 else FLAG_P
        index = next_index
    raise Skip("runs too long")


# ----------------------------------------------------------------- programs

class Program:
    """Assembly with labels: '>name' is a branch offset to a label, '@name' its address."""

    def __init__(self):
        self.lines = []
        self.labels = {}

    def __len__(self):
        return len(self.lines)

    def add(self, line):
        self.lines.append(line)

    def label(self, name):
        self.labels[name] = len(self.lines)

    def assemble(self):
        assembled = []
        for index, line in enumerate(self.lines):
            def resolve(match):
                target = self.labels[match.group(2)]
                if match.group(1) == ">":
                    return str(4 * (target - index))
                return str(CODE_BASE + 4 * target)
            assembled.append(re.sub(r"([>@])(\w+)", resolve, line))
        return assembled


def reg(rng):
    return f"R{rng.randint(1, 8)}"


def branch(rng):
    return rng.choice(list(TAKEN))


def alu_instruction(rng):
    """Arithmetic, compares, and loads and stores to the first 10 words, using
    R9 = 0 as the base and R16 as a register offset."""
    kind = rng.choices(["MUL", "CMP", "CML", "IMM", "REG", "MEM"], weights=[3, 2, 1, 1, 5, 3])[0]
    if kind == "MEM":
        word = 4 * rng.randint(0, CHECKED_WORDS - 1)
        return rng.choice([f"LOAD {reg(rng)},R9,#{word}", f"STORE {reg(rng)},R9,#{word}",
                           f"LDR {reg(rng)},R9,R16", f"STR {reg(rng)},R9,R16"])
    if kind == "MUL":
        return f"MUL {reg(rng)},{reg(rng)},{reg(rng)}"
    if kind == "CMP":
        return f"CMP {reg(rng)},{reg(rng)}"
    if kind == "CML":
        return f"CML {reg(rng)},#{rng.randint(-3, 3)}"
    if kind == "IMM":
        return f"{rng.choice(['ADDL', 'SUBL'])} {reg(rng)},{reg(rng)},#{rng.randint(-9, 9)}"
    return f"{rng.choice(['ADD', 'SUB', 'AND', 'OR', 'XOR'])} {reg(rng)},{reg(rng)},{reg(rng)}"


def start(program, rng):
    for number in range(1, 9):
        program.add(f"MOVC R{number},#{rng.randint(-5, 9)}")
    program.add("MOVC R9,#0")
    program.add(f"MOVC R16,#{4 * rng.randint(0, CHECKED_WORDS - 1)}")
    program.add("CML R1,#0")


def add_unreachable(program, label):
    """Jump over instructions that would be errors if they committed. They are
    only fetched on wrong paths, so they must not change the result."""
    program.add(f"MOVC R20,#@{label}")
    program.add("JUMP R20,#0")
    program.add("LOAD R30,R1,#1")     # misaligned data address
    program.add("ADD R1,R29,R28")     # registers never written
    program.add("DIV R1,R2,R3")       # unsupported opcode
    program.add("JUMP R3,#7")         # bad jump target
    program.add("HALT")
    program.label(label)


def loop_program(rng):
    """Counted loops full of forward branches and of jumps, calls and returns
    to nearby code, so the BTB, return stack and BIS see many wrong guesses."""
    program = Program()
    start(program, rng)
    for loop in range(rng.randint(2, 6)):
        counter = f"R{10 + loop}"
        program.add(f"MOVC {counter},#{rng.randint(1, 5)}")
        program.label(f"top{loop}")
        end = len(program) + rng.randint(4, 14)
        while len(program) < end:
            remaining = end - len(program)
            kind = rng.random()
            if kind < 0.08:
                program.add("NOP")
            elif kind < 0.35 and remaining > 1:
                program.add(f"{branch(rng)} #{4 * rng.randint(1, remaining)}")
            elif kind < 0.45 and remaining > 2:
                target = rng.randint(len(program) + 2, end)
                program.add(f"MOVC R20,#{CODE_BASE + 4 * target}")
                program.add(rng.choice(["JUMP R20,#0", "JALR R21,R20,#0", "RET R20"]))
            else:
                program.add(alu_instruction(rng))
        program.add(f"SUBL {counter},{counter},#1")
        program.add(f"BP #>top{loop}")
        if rng.random() < 0.5:
            add_unreachable(program, f"skip{loop}")
    program.add("HALT")
    return program


def add_body(program, rng, steps, callees, name, link=None):
    for step in range(steps):
        kind = rng.random()
        if kind < 0.3 and callees:
            callee = rng.choice(callees)
            program.add(f"JALR R{20 + callee},R{10 + callee},#0")
        elif kind < 0.5:
            skip = f"{name}_{step}"
            program.add(f"{branch(rng)} #>{skip}")
            for _ in range(rng.randint(1, 3)):
                program.add(f"ADDL {reg(rng)},{reg(rng)},#{rng.randint(-3, 3)}")
            if link and rng.random() < 0.3:
                program.add(f"RET {link}")
            program.label(skip)
        else:
            program.add(alu_instruction(rng))


def call_program(rng):
    """A counted main loop calling functions that call deeper ones, often more
    than 4 deep, with some returns made by JUMP so the return stack goes stale.
    Function f is at the address in R(10+f) and returns through R(20+f)."""
    program = Program()
    functions = rng.randint(1, 7)
    start(program, rng)
    for f in range(functions):
        program.add(f"MOVC R{10 + f},#@F{f}")
    program.add(f"MOVC R30,#{rng.randint(1, 4)}")
    program.label("main")
    add_body(program, rng, rng.randint(2, 6), list(range(functions)), "main")
    program.add("SUBL R30,R30,#1")
    program.add("BP #>main")
    program.add("HALT")
    for f in range(functions):
        link = f"R{20 + f}"
        program.label(f"F{f}")
        add_body(program, rng, rng.randint(1, 4), list(range(f + 1, functions)), f"F{f}", link)
        program.add(f"RET {link}" if rng.random() < 0.85 else f"JUMP {link},#0")
    return program


# ---------------------------------------------------------------- comparison

def expected_values(result):
    retired, registers, flags, memory = result
    return retired, [value or 0 for value in registers], flags or 0, memory


def run_check(check, programs):
    """Return {path: (retired, registers, flags)} from the simulator, plus problems."""
    output = subprocess.run([check, *programs], capture_output=True, text=True, check=True)
    results, problems, summary = {}, {}, ""
    for line in output.stdout.splitlines():
        path, rest = line.split(" ", 1)
        if path == "summary":
            summary = rest
        elif rest.startswith("BAD"):
            problems[path] = rest
        else:
            fields = [int(field) for field in rest.split()]
            status, retired, registers, flags, memory = (
                fields[0], fields[1], fields[2:34], fields[34], fields[35:])
            if status != 1:
                problems[path] = f"did not halt (cpu_step returned {status})"
            else:
                results[path] = (retired, registers, flags, memory)
    return results, problems, summary


def p1_copy(lines):
    """Rewrite a program for the Project 1 simulator, or None if it can't run it."""
    copy = []
    for line in lines:
        opcode, args = parse(line)
        if opcode == "DIV":
            return None
        if opcode == "RET":
            line = f"JUMP R{args[0]},#0"
        elif opcode == "XOR":
            line = "EX-OR" + line[3:]
        copy.append(line)
    return copy


def run_p1(apex_sim, path):
    commands = f"Simulate {P1_CYCLES}\nDisplay\nq\n"
    output = subprocess.run([apex_sim, path], input=commands, capture_output=True, text=True).stdout
    state = re.search(r"Retired=(\d+) Halted=(\d+)", output)
    cc = re.search(r"CC: Z=(\d) N=(\d) P=(\d)", output)
    registers = dict(re.findall(r"R(\d+)\s*\[\s*(-?\d+)\s*\]", output))
    words = dict(re.findall(r"MEM\[(\d+)\] = (-?\d+)", output))
    if not state or not cc or len(registers) != 32 or state.group(2) != "1":
        return None
    flags = FLAG_Z * int(cc.group(1)) + FLAG_N * int(cc.group(2)) + FLAG_P * int(cc.group(3))
    memory = [int(words.get(str(4 * word), "0")) for word in range(CHECKED_WORDS)]
    return int(state.group(1)), [int(registers[str(n)]) for n in range(32)], flags, memory


def report(name, total, failures):
    for path, message in failures[:5]:
        print(f"  {path}: {message}")
    print(f"{name}: {total} programs, {len(failures)} failed")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("check", help="the check program built from check.c")
    parser.add_argument("folder", help="where to write the generated programs")
    parser.add_argument("--count", type=int, default=3000, help="programs of each kind")
    parser.add_argument("--p1", help="the Project 1 apex_sim to compare as well")
    args = parser.parse_args()
    os.makedirs(args.folder, exist_ok=True)

    failed = False
    for make in (loop_program, call_program):
        expected, p1_programs = {}, {}
        seed = 0
        while len(expected) < args.count:
            seed += 1
            lines = make(random.Random(seed)).assemble()
            try:
                result = interpret(lines)
            except Skip:
                continue
            path = os.path.join(args.folder, f"{make.__name__}_{seed}.asm")
            with open(path, "w") as file:
                file.write("\n".join(lines) + "\n")
            expected[path] = expected_values(result)
            copy = p1_copy(lines)
            if args.p1 and copy:
                p1_programs[path[:-4] + "_p1.asm"] = (copy, lines)

        results, problems, summary = run_check(args.check, list(expected))
        failures = list(problems.items())
        for path, want in expected.items():
            if path in results and results[path] != want:
                failures.append((path, f"got {results[path]}, expected {want}"))
        report(f"{make.__name__} on Project 2 ({summary})", len(expected), failures)
        failed |= bool(failures)

        if args.p1:
            failures, compared = [], 0
            for path, (copy, lines) in p1_programs.items():
                try:
                    want = expected_values(interpret(lines, cmp_first_minus_second=False))
                except Skip:
                    continue  # with the other CMP direction it may never halt
                with open(path, "w") as file:
                    file.write("\n".join(copy) + "\n")
                compared += 1
                got = run_p1(args.p1, path)
                if got != want:
                    failures.append((path, f"got {got}, expected {want}"))
            report(f"{make.__name__} on Project 1", compared, failures)
            failed |= bool(failures)

    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
