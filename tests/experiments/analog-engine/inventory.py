# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
"""E-13 coverage inventory, phase 0 (SN-311).

Classifies every element of the example netlists written by
analog-netlist-dump by the element scope of slice 1 (E-13 plan, "Element
scope, slice 1"):

- exact: R, C, L, K, independent V and I (DC, PULSE, SIN, PWL, external),
  E, G with constant gains, F, H, S with an SW model, B sources affine in
  the unknowns (coefficients from parameters only) or piecewise linear
  (max, min, abs, u, comparisons, ?:, pwl);
- approx: D (a PWL fit of the exponential model);
- optional: B sources whose only nonlinearity is tanh of an affine argument
  (a saturated 3-segment ramp, off by default, counted apart);
- unsupported: everything else, with the reason.

A "parameter" node is one whose voltage no unknown can change: ground, a node
driven by a voltage source from another parameter node (external pin-driver
sources, controls, DC supplies), or by a B voltage source whose expression is
a parameter itself.

Usage: python inventory.py <netlist dir> <output.md> [<output.json>]
"""
import collections
import glob
import json
import os
import re
import sys

CONST, AFFINE, PWL, TANH, STAIR, NONLIN = range(6)
CLASS_NAME = {CONST: "const", AFFINE: "affine", PWL: "pwl", TANH: "tanh", STAIR: "floor", NONLIN: "nonlinear"}


# ----------------------------------------------------------------------------
# Expression parsing (the subset of ngspice B-source syntax the library uses)
# ----------------------------------------------------------------------------
TOKEN = re.compile(r"\s*(?:(\"[^\"]*\")|(\d+\.?\d*(?:[eE][-+]?\d+)?[a-zA-Z]*|\.\d+(?:[eE][-+]?\d+)?[a-zA-Z]*)"
                   r"|([A-Za-z_][\w.#]*)|(\*\*|==|!=|<=|>=|&&|\|\||[-+*/^(),?:<>!]))")


NODE_ARGS = re.compile(r"(?<![\w.])([VvIi])\s*\(\s*([^,()\"]+?)\s*(?:,\s*([^,()\"]+?)\s*)?\)")


def quote_nodes(text):
    """V(a,b) and I(x) with their arguments quoted: node names may start with a digit (3V3)."""
    def repl(m):
        args = [f'"{a}"' for a in m.groups()[1:] if a is not None]
        return f"{m.group(1)}({','.join(args)})"
    return NODE_ARGS.sub(repl, text)


def tokenize(text):
    text = quote_nodes(text)
    pos, out = 0, []
    while pos < len(text):
        m = TOKEN.match(text, pos)
        if not m:
            if text[pos:].strip() == "":
                break
            raise ValueError(f"cannot read '{text[pos:pos + 10]}'")
        pos = m.end()
        string, num, name, op = m.groups()
        if string:
            out.append(("str", string[1:-1]))
        else:
            out.append(("num", num) if num else ("name", name) if name else ("op", op))
    return out


class Parser:
    def __init__(self, text):
        self.t = tokenize(text)
        self.i = 0

    def peek(self):
        return self.t[self.i] if self.i < len(self.t) else ("end", "")

    def take(self, value=None):
        tok = self.peek()
        if value is not None and tok[1] != value:
            raise ValueError(f"expected {value}, found {tok[1]}")
        self.i += 1
        return tok

    def parse(self):
        e = self.ternary()
        if self.peek()[0] != "end":
            raise ValueError(f"unexpected {self.peek()[1]}")
        return e

    def ternary(self):
        c = self.logic()
        if self.peek()[1] == "?":
            self.take("?")
            a = self.ternary()
            self.take(":")
            b = self.ternary()
            return ("?:", c, a, b)
        return c

    def logic(self):
        e = self.compare()
        while self.peek()[1] in ("&&", "||"):
            op = self.take()[1]
            e = (op, e, self.compare())
        return e

    def compare(self):
        e = self.additive()
        while self.peek()[1] in ("<", ">", "<=", ">=", "==", "!="):
            op = self.take()[1]
            e = (op, e, self.additive())
        return e

    def additive(self):
        e = self.term()
        while self.peek()[1] in ("+", "-"):
            op = self.take()[1]
            e = (op, e, self.term())
        return e

    def term(self):
        e = self.unary()
        while self.peek()[1] in ("*", "/"):
            op = self.take()[1]
            e = (op, e, self.unary())
        return e

    def unary(self):
        if self.peek()[1] in ("-", "+", "!"):
            op = self.take()[1]
            return ("neg" if op == "-" else "not" if op == "!" else "pos", self.unary())
        return self.power()

    def power(self):
        e = self.atom()
        if self.peek()[1] in ("^", "**"):
            self.take()
            return ("^", e, self.unary())
        return e

    def atom(self):
        kind, value = self.take()
        if kind == "num":
            return ("num", value)
        if kind == "str":
            return ("name", value)
        if kind == "op" and value == "(":
            e = self.ternary()
            self.take(")")
            return e
        if kind == "name":
            if self.peek()[1] == "(":
                self.take("(")
                args = []
                if self.peek()[1] != ")":
                    args.append(self.ternary())
                    while self.peek()[1] == ",":
                        self.take(",")
                        args.append(self.ternary())
                self.take(")")
                return ("call", value.lower(), args)
            return ("name", value.lower())
        raise ValueError(f"unexpected {value}")


def classify(e, fixed):
    """Class of an expression tree; `fixed` is the set of parameter nodes."""
    tag = e[0]
    if tag == "num":
        return CONST
    if tag == "name":
        return CONST  # time, temper, pi, parameters
    if tag in ("neg", "pos"):
        return classify(e[1], fixed)
    if tag == "not":
        c = classify(e[1], fixed)
        return CONST if c == CONST else max(c, PWL)
    if tag == "call":
        name, args = e[1], e[2]
        if name in ("v", "i"):
            if name == "i":
                return AFFINE  # a branch current is an unknown
            nodes = [a[1].lower() if a[0] in ("name", "num") else None for a in args]
            if all(n is not None and n in fixed for n in nodes):
                return CONST
            return AFFINE
        cs = [classify(a, fixed) for a in args]
        top = max(cs) if cs else CONST
        if top == CONST:
            return CONST
        if name in ("max", "min", "abs", "u", "pwl", "uramp", "sgn", "sign", "limit"):
            return max(top, PWL)
        if name == "asin" and args and args[0][0] == "call" and args[0][1] == "sin":
            inner = classify(args[0][2][0], fixed)
            return max(PWL, inner) if inner <= PWL else NONLIN
        if name == "tanh":
            return TANH if top == AFFINE else NONLIN
        if name == "floor":
            return STAIR if top <= PWL else NONLIN
        return NONLIN
    if tag in ("+", "-"):
        return max(classify(e[1], fixed), classify(e[2], fixed))
    if tag == "*":
        a, b = classify(e[1], fixed), classify(e[2], fixed)
        if a == CONST:
            return b
        if b == CONST:
            return a
        return NONLIN
    if tag == "/":
        a, b = classify(e[1], fixed), classify(e[2], fixed)
        return a if b == CONST else NONLIN
    if tag == "^":
        a, b = classify(e[1], fixed), classify(e[2], fixed)
        return CONST if a == CONST and b == CONST else NONLIN
    if tag in ("<", ">", "<=", ">=", "==", "!=", "&&", "||"):
        a, b = classify(e[1], fixed), classify(e[2], fixed)
        top = max(a, b)
        return CONST if top == CONST else max(top, PWL)
    if tag == "?:":
        cs = [classify(x, fixed) for x in e[1:]]
        top = max(cs)
        return CONST if top == CONST else max(top, PWL)
    raise ValueError(f"unknown node {tag}")


def products_of_unknowns(e, fixed):
    """True when a nonlinear class comes from a product of two unknowns."""
    if e[0] == "*":
        a, b = classify(e[1], fixed), classify(e[2], fixed)
        if a != CONST and b != CONST:
            return True
    return any(isinstance(x, tuple) and products_of_unknowns(x, fixed) for x in e[1:]
               if isinstance(x, tuple)) or (e[0] == "call" and any(products_of_unknowns(a, fixed) for a in e[2]))


def nonlinear_functions(e, fixed, out):
    if e[0] == "call" and e[1] not in ("v", "i"):
        cs = [classify(a, fixed) for a in e[2]]
        if cs and max(cs) != CONST and e[1] not in ("max", "min", "abs", "u", "pwl", "tanh", "floor", "asin"):
            out.add(e[1])
        for a in e[2]:
            nonlinear_functions(a, fixed, out)
    else:
        for x in e[1:]:
            if isinstance(x, tuple):
                nonlinear_functions(x, fixed, out)


# ----------------------------------------------------------------------------
# Netlist reading
# ----------------------------------------------------------------------------
def read_netlist(path):
    elements, models, title = [], {}, None
    for raw in open(path, encoding="utf-8"):
        line = raw.strip()
        if line.startswith("* example "):
            title = line[len("* example "):]
            continue
        if not line or line.startswith("*"):
            continue
        if line.lower().startswith(".model"):
            parts = line.split()
            models[parts[1].lower()] = re.match(r"(\w+)", parts[2]).group(1).upper()
            continue
        if line.startswith("."):
            continue
        elements.append(line)
    return title, elements, models


def node_list(line):
    letter = line[0].upper()
    toks = line.split()
    count = {"R": 2, "C": 2, "L": 2, "V": 2, "I": 2, "D": 2, "B": 2, "E": 4, "G": 4, "F": 2, "H": 2, "S": 4,
             "W": 2, "Q": 3, "M": 4, "J": 3, "K": 0}.get(letter)
    if letter == "X":
        return toks[1:-1]
    return toks[1:1 + count] if count else []


def fixed_nodes(elements):
    fixed = {"0"}
    changed = True
    while changed:
        changed = False
        for line in elements:
            letter = line[0].upper()
            toks = line.split()
            if letter == "V":
                a, b = toks[1].lower(), toks[2].lower()
            elif letter == "B" and re.search(r"\bV\s*=", line, re.I):
                a, b = toks[1].lower(), toks[2].lower()
                expr = line.split("=", 1)[1]
                try:
                    if classify(Parser(expr).parse(), fixed) != CONST:
                        continue
                except ValueError:
                    continue
            else:
                continue
            if a in fixed and b not in fixed:
                fixed.add(b)
                changed = True
            elif b in fixed and a not in fixed:
                fixed.add(a)
                changed = True
    return fixed


def classify_element(line, models, fixed):
    """Returns (kind, verdict, reason); verdict exact / approx / optional / unsupported."""
    letter = line[0].upper()
    toks = line.split()
    if letter in "RCLK":
        return letter, "exact", ""
    if letter in "VI":
        m = re.search(r"\b(PULSE|SIN|PWL|EXP|SFFM|AM)\b", line, re.I)
        kind = (m.group(1).upper() if m else ("external" if "external" in line.lower() else "DC"))
        if kind in ("EXP", "SFFM", "AM"):
            return f"{letter} {kind}", "unsupported", f"{kind} waveform"
        return f"{letter} {kind}", "exact", ""
    if letter in "EG":
        if re.search(r"\b(poly|value|table)\b", line, re.I) or "=" in line:
            return letter, "unsupported", "nonlinear controlled source"
        return letter, "exact", ""
    if letter in "FH":
        return letter, "exact", ""
    if letter == "S":
        model = models.get(toks[5].lower() if len(toks) > 5 else "", "")
        return "S", ("exact" if model == "SW" else "unsupported"), ("" if model == "SW" else f"model {model}")
    if letter == "W":
        return "W (CSW)", "unsupported", "current-controlled switch (not in slice 1)"
    if letter == "D":
        return "D", "approx", "PWL fit of the exponential diode"
    if letter in "QMJ":
        name = {"Q": "bipolar transistor", "M": "MOSFET", "J": "JFET"}[letter]
        return letter, "unsupported", name
    if letter == "X":
        return "X", "unsupported", "subcircuit"
    if letter == "A":
        return "A", "unsupported", "XSPICE code model"
    if letter == "B":
        expr = line.split("=", 1)[1] if "=" in line else ""
        try:
            tree = Parser(expr).parse()
        except ValueError as error:
            return "B unreadable", "unsupported", str(error)
        c = classify(tree, fixed)
        if c in (CONST, AFFINE):
            return "B affine", "exact", ""
        if c == PWL:
            return "B pwl", "exact", ""
        if c == TANH:
            return "B tanh", "optional", "tanh of an affine argument"
        if c == STAIR:
            return "B floor", "unsupported", "floor of an unknown (staircase)"
        if products_of_unknowns(tree, fixed):
            return "B product", "unsupported", "product of two unknowns"
        funcs = set()
        nonlinear_functions(tree, fixed, funcs)
        if "ddt" in funcs:
            return "B ddt", "unsupported", "time derivative"
        return "B nonlinear", "unsupported", "nonlinear function of unknowns: " + ",".join(sorted(funcs) or ["?"])
    return letter, "unsupported", "unknown element"


def main():
    netdir, out_md = sys.argv[1], sys.argv[2]
    out_json = sys.argv[3] if len(sys.argv) > 3 else None
    examples = []
    for path in sorted(glob.glob(os.path.join(netdir, "*.cir"))):
        title, elements, models = read_netlist(path)
        fixed = fixed_nodes(elements)
        counts = collections.Counter()
        kinds = collections.Counter()
        reasons = collections.Counter()
        kinds_unsupported = set()
        has_tanh = False
        for line in elements:
            kind, verdict, reason = classify_element(line, models, fixed)
            counts[verdict] += 1
            kinds[(kind, verdict)] += 1
            if verdict == "unsupported":
                kinds_unsupported.add(kind)
                reasons[f"{kind}: {reason}"] += 1
            if verdict == "optional":
                has_tanh = True
        if kinds_unsupported:
            status = "unsupported"
        elif has_tanh:
            status = "with optional tanh"
        elif counts["approx"]:
            status = "approx"
        else:
            status = "exact"
        examples.append(dict(file=os.path.basename(path), example=title, elements=len(elements),
                             counts=dict(counts), kinds={f"{k}|{v}": n for (k, v), n in kinds.items()},
                             unsupported_kinds=sorted(kinds_unsupported), reasons=dict(reasons), status=status))

    # Per element kind: in how many examples it appears, and how many examples
    # it blocks alone (they would run if this kind were supported).
    kind_rows = collections.defaultdict(lambda: dict(elements=0, examples=0, blocks_alone=0, blocks=0, verdict=""))
    for ex in examples:
        seen = set()
        for key, n in ex["kinds"].items():
            kind, verdict = key.split("|")
            row = kind_rows[kind]
            row["elements"] += n
            row["verdict"] = verdict
            if kind not in seen:
                row["examples"] += 1
                seen.add(kind)
        blockers = set(ex["unsupported_kinds"])
        tanh = any(k.startswith("B tanh") for k in ex["kinds"])
        if tanh:
            blockers.add("B tanh")
        for k in blockers:
            kind_rows[k]["blocks"] += 1
        if len(blockers) == 1:
            kind_rows[next(iter(blockers))]["blocks_alone"] += 1

    status_count = collections.Counter(ex["status"] for ex in examples)
    lines = ["# E-13 coverage inventory (phase 0)", "",
             "Generated by `tests/experiments/analog-engine/inventory.py` from the netlists",
             "`analog-netlist-dump` writes (interactive mode, segment start 0).", "",
             f"Examples: {len(examples)}. Exact: {status_count['exact']}; with approximate diodes only: "
             f"{status_count['approx']}; supported only with the optional tanh ramp: "
             f"{status_count['with optional tanh']}; not supported: {status_count['unsupported']}.", "",
             "## Per element kind, by coverage gain", "",
             "Gain: examples that would run if this kind were supported (the kind is their only obstacle); "
             "then examples it blocks at all.", "",
             "| Kind | Class | Elements | Examples using it | Examples it alone blocks | Examples it blocks |",
             "|---|---|---|---|---|---|"]
    order = sorted(kind_rows.items(), key=lambda kv: (-kv[1]["blocks_alone"], -kv[1]["blocks"], -kv[1]["elements"]))
    for kind, row in order:
        lines.append(f"| {kind} | {row['verdict']} | {row['elements']} | {row['examples']} | "
                     f"{row['blocks_alone']} | {row['blocks']} |")
    lines += ["", "## Per example", "",
              "| Example | Elements | Exact | Approx | Optional | Unsupported | Status | Obstacles |",
              "|---|---|---|---|---|---|---|---|"]
    for ex in examples:
        c = ex["counts"]
        obstacles = "; ".join(f"{k} ×{n}" for k, n in sorted(ex["reasons"].items()))
        lines.append(f"| {ex['file'][:-4]} | {ex['elements']} | {c.get('exact', 0)} | {c.get('approx', 0)} | "
                     f"{c.get('optional', 0)} | {c.get('unsupported', 0)} | {ex['status']} | {obstacles} |")
    with open(out_md, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    if out_json:
        with open(out_json, "w", encoding="utf-8", newline="\n") as f:
            json.dump(dict(examples=examples, kinds=dict(kind_rows), status=dict(status_count)), f, indent=1)
            f.write("\n")
    print(dict(status_count))


if __name__ == "__main__":
    main()
