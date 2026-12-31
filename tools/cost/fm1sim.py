#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# The FM-1's own machine code run on a PC: an ELF for its processor (pi32v2) made C, one statement an instruction, each run of
# instructions counted: what a block of sound costs on the FM-1, without one (tools/cost/fm1cost.sh).
# The code is read from llvm-objdump's text; the memory is one array, addresses as they are; the registers r0..r15 sp.
#   fm1sim.py ELF LLVM_BIN OUT_PREFIX PARTS     writes OUT_PREFIX0.c .. (PARTS of them) and OUT_PREFIX.h
import re, struct, subprocess, sys

elf, tc, out, parts = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4])
raw = open(elf, "rb").read()
sh = subprocess.run([f"{tc}/llvm-readelf", "-SW", elf], capture_output=True, text=True).stdout
secs = [(m[1], int(m[2], 16), int(m[3], 16), int(m[4], 16), m[5]) for m in re.finditer(r"\]\s+(\S+)\s+PROGBITS\s+([0-9a-f]+)\s+([0-9a-f]+)\s+([0-9a-f]+)\s+\S+\s+([A-Z]+)", sh)]
text = [s for s in secs if "X" in s[4]]
def byte(a):
    for n, va, off, size, f in secs:
        if va <= a < va + size and "A" in f: return raw[off + a - va]
    raise SystemExit(f"no byte at {a:x}")

def dis(lo, hi):                                         # the instructions of [lo, hi[: (address, bytes, text)
    t = subprocess.run([f"{tc}/llvm-objdump", "-d", f"--start-address={lo}", f"--stop-address={hi}", elf], capture_output=True, text=True).stdout
    r = []
    for l in t.splitlines():
        m = re.match(r"^\s*([0-9a-f]+): ((?:[0-9a-f]{2} )+)\s*(.*)$", l)
        if m: r.append((int(m[1], 16), bytes.fromhex(m[2]), re.sub(r"\s+", " ", m[3]).strip()))
    return r

funcs = {}
for l in subprocess.run([f"{tc}/llvm-nm", "-n", elf], capture_output=True, text=True).stdout.splitlines():
    a, k, n = l.split()[:3]
    if k in "tTwW" and not n.startswith(".L") and any(s[1] <= int(a, 16) < s[1] + s[3] for s in text): funcs.setdefault(int(a, 16), n)
starts = sorted(funcs)
ins, tables = [], {}                                     # (a switch's table, tbb / tbh, sits after its jump: entry e goes to the table + 2 e)
for n, va, off, size, f in text:
    at, end = va, va + size
    while at < end:
        for a, b, t in dis(at, end):
            ins.append((a, b, t)); at = a + len(b)
            m = re.match(r"tb([bh]) \[(r\d+)\]$", t)
            if m:
                w, k, e, first = 1 if m[1] == "b" else 2, 0, [], 1 << 40
                while at + k * w < first:
                    v = byte(at + k * w) | (byte(at + k * w + 1) << 8 if w == 2 else 0)
                    e.append(at + 2 * v); k += 1
                    if v: first = min(first, at + 2 * v)
                tables[a] = e; at = first; break
            m = re.match(r"goto (r\d+)$", t)              # (or a table of words, the cases' addresses, after it: its address in the two or three instructions before)
            if m:
                c = [int(x[1], 0) for x in (re.match(r"r\d+ = (\d+)$", i[2]) for i in ins[-5:-1]) if x and at <= int(x[1], 0) < at + 4]
                if c and any(re.match(m[1] + r" = \[r\d+\+r\d+<<2\]$", i[2]) for i in ins[-4:-1]):
                    k, e, first = c[0], [], 1 << 40
                    while k < first and k + 4 <= end:
                        v = byte(k) | byte(k + 1) << 8 | byte(k + 2) << 16 | byte(k + 3) << 24
                        if not va <= v < va + size: break
                        e.append(v); k += 4
                        if v >= k: first = min(first, v)
                    tables[a] = e; at = k; break
        else: break

R = r"(r\d+|sp)"
num = lambda s: f"{int(s, 0) & 0xFFFFFFFF}u"
def val(v):
    if v == "sp": return "SP"
    return v if re.match(r"r\d+$", v) else num(v)
def f(v): return f"F({val(v)})"
def tgt(a, b, t): return a + len(b) + int(re.search(r"(?:goto|call|callns) (-?\d+) <", t)[1])   # (counted from the next instruction)
def cond(c, kind):
    m = re.match(r"--(r\d+) (==|!=) 0$", c)
    if m: return f"--{m[1]} {m[2]} 0"
    m = re.match(r"\((\w+) & (\w+)\) (==|!=) 0$", c)
    if m: return f"({val(m[1])} & {val(m[2])}) {m[3]} 0"
    m = re.match(r"(\S+) (u?)(==|!=|<=|>=|<|>) (\S+)$", c)
    if not m: raise ValueError(c)
    a, u, o, b = m.groups()
    if kind == "if": return f"{val(a)} {o} {val(b)}"
    if kind == "ifs": return f"(int32_t){val(a)} {o} (int32_t){val(b)}"
    x = f"{f(a)} {o} {f(b)}"                             # (u: true too when they do not compare, a NaN)
    if u and o == "!=": return x
    return f"(UN({f(a)}, {f(b)}) || {x})" if u else x if o != "!=" else f"(!UN({f(a)}, {f(b)}) && {x})"
def regs(s):
    o = []
    for p in s.split(","):
        p = p.strip(); m = re.match(r"r(\d+)-r(\d+)$", p)
        o += [f"r{k}" for k in range(int(m[1]), int(m[2]) - 1, -1)] if m else [p]
    return o
def addr(a):                                             # inside [ ]: (what comes before, the address, what comes after)
    a = a.strip()
    m = re.match(R + r"\+\+=(\S+)$", a)
    if m: return "", val(m[1]), f"{val(m[1])} += {val(m[2])};"
    m = re.match(r"\+\+" + R + r"=(\S+)$", a)
    if m: return f"{val(m[1])} += {val(m[2])};", val(m[1]), ""
    m = re.match(R + r"\+(r\d+)<<(\d)$", a)
    if m: return "", f"{val(m[1])} + ({m[2]} << {m[3]})", ""
    m = re.match(R + r"\+(\S+)$", a)
    if m: return "", f"{val(m[1])} + {val(m[2])}", ""
    if not re.match(R + "$", a): raise ValueError(a)
    return "", val(a), ""
FL = {"+": "fadd", "-": "fadd", "*": "fmul", "/": "fdiv"}
def pair(p): h, l = p.split("_"); return f"((uint64_t){h} << 32 | {l})"
def setp(p, e): h, l = p.split("_"); return f"{{ uint64_t q_ = {e}; {l} = (uint32_t)q_; {h} = (uint32_t)(q_ >> 32); }}"
def one(at, b, t):                                       # an instruction: (its kind, C)
    if t in ("csync", "ssync", "nop") or t.startswith("pfetch"): return "int", ";"
    if t == "rts": return "ret", "return;"
    m = re.match(r"\[--sp\] = \{(.*)\}$", t) or re.match(r"\[--sp\] = (\S+)$", t)
    if m: return "push%d" % len(regs(m[1])), " ".join(f"SP -= 4;" if x == "rets" else f"SP -= 4; W32(SP, {x});" for x in regs(m[1]))
    m = re.match(r"\{(.*)\} = \[sp\+\+\]$", t) or re.match(r"(\S+) = \[sp\+\+\]$", t)
    if m:
        L = regs(m[1]); s = " ".join("SP += 4;" if x in ("pc", "rets") else f"{x} = R32(SP); SP += 4;" for x in reversed(L))
        return ("ret" if "pc" in L else "pop") + str(len(L)), s + (" return;" if "pc" in L else "")
    m = re.match(r"(ifs?|iff) \((.*)\) goto (.*)$", t)
    if m:
        a = tgt(at, b, t); return "br", f"if ({cond(m[2], m[1])}) {{ T; " + (f"F{a:x}(); return; }}" if a in funcs else f"goto L{a:x}; }}")
    m = re.match(r"goto (-?\d+ <.*>)$", t)
    if m: a = tgt(at, b, t); return "jump", (f"F{a:x}(); return;" if a in funcs else f"goto L{a:x};")
    m = re.match(r"(?:call|callns) (-?\d+ <.*>)$", t)
    if m: return "call", f"F{tgt(at, b, t):x}();"
    m = re.match(r"(?:call|callns) (r\d+)$", t)
    if m: return "call", f"CALL({m[1]});"
    m = re.match(r"goto (r\d+)$", t)
    if m and at in tables: return "jump", f"switch ({m[1]}) {{ " + " ".join(f"case 0x{a:x}: goto L{a:x};" for a in sorted(set(tables[at]))) + " default: BAD(0x%xu); }" % at
    if m: return "jump", f"CALL({m[1]}); return;"
    m = re.match(r"tb([bh]) \[(r\d+)\]$", t)               # (the register: how far in the table, in bytes)
    if m: return "jump", f"switch ({m[2]}) {{ " + " ".join(f"case {k * (1 + (m[1] == 'h'))}: goto L{a:x};" for k, a in enumerate(tables[at]) if a != at + len(b)) + " default: BAD(0x%xu); }" % at
    m = re.match(R + r" = ([bh]?)\[(.*?)\](?: \((u|s)\))?$", t)
    if m:
        d, w, a, sg = m.groups(); pre, ad, post = addr(a)
        e = {"": "R32(%s)", "b": "R8(%s)", "h": "R16(%s)"}[w] % ad
        if sg == "s" and w: e = {"b": "(uint32_t)(int32_t)(int8_t)", "h": "(uint32_t)(int32_t)(int16_t)"}[w] + e
        return "load", f"{{ {pre} uint32_t t_ = {e}; {post} {val(d)} = t_; }}"
    m = re.match(r"([bh]?)\[(.*?)\] (\+|-|&|\||\^)= (\S+)$", t)
    if m:
        w, a, o, v = m.groups(); pre, ad, post = addr(a); n = {"": "32", "b": "8", "h": "16"}[w]
        return "store", f"{{ {pre} uint32_t a_ = {ad}; W{n}(a_, R{n}(a_) {o} {val(v)}); {post} }}"
    m = re.match(r"([bh]?)\[(.*?)\] (\||&|\^)= (~?)\(?(\S+) << (r\d+)\)?$", t)
    if m:
        w, a, o, no, v, by = m.groups(); pre, ad, post = addr(a); n = {"": "32", "b": "8", "h": "16"}[w]
        return "store", f"{{ {pre} uint32_t a_ = {ad}; W{n}(a_, R{n}(a_) {o} {no}SHL({val(v)}, {by})); {post} }}"
    m = re.match(r"([bh]?)\[(.*?)\] = (\S+)$", t)
    if m:
        w, a, v = m.groups(); pre, ad, post = addr(a); n = {"": "32", "b": "8", "h": "16"}[w]
        return "store", f"{{ {pre} W{n}({ad}, {val(v)}); {post} }}"
    m = re.match(R + r" = (\S+) ([-+*/]) (\S+) \(f\)$", t)
    if m: return FL[m[3]], f"{val(m[1])} = U({f(m[2])} {m[3]} {f(m[4])});"
    m = re.match(R + r" = itof\((\w+)\)$", t)
    if m: return "fcvt", f"{val(m[1])} = U((float)(int32_t){val(m[2])});"
    m = re.match(R + r" = utof\((\w+)\)$", t)
    if m: return "fcvt", f"{val(m[1])} = U((float){val(m[2])});"
    m = re.match(R + r" = fto([iu])\((\w+)\) \((trunc|floor)\)$", t)
    if m: return "fcvt", f"{val(m[1])} = FTO{m[2].upper()}({f(m[3]) if m[4] == 'trunc' else 'FLOOR(' + f(m[3]) + ')'});"
    m = re.match(R + r" ([-+])= (\S+) \* (\S+) \(f\)$", t)   # (rounds twice, as the product then the sum do: checked on an FM-1)
    if m: return "fmac", f"{{ float p_ = {f(m[3])} * {f(m[4])}; {val(m[1])} = U({f(m[1])} {m[2]} p_); }}"
    m = re.match(R + r" = f(min|max)\((\w+), (\w+)\)$", t)   # (one NaN: the other; of -0 and 0, fmin takes -0, fmax 0)
    if m: return "fcvt", f"{val(m[1])} = F{m[2].upper()}({val(m[3])}, {val(m[4])});"
    m = re.match(R + r" = sat16\((\w+)\) \(s\)$", t)
    if m: return "int", f"{val(m[1])} = (int32_t){val(m[2])} > 32767 ? 32767u : (int32_t){val(m[2])} < -32768 ? (uint32_t)-32768 : {val(m[2])};"
    m = re.match(R + r" = (umin|umax|smin|smax)\((\w+), (\w+)\)$", t)
    if m:
        d, k, a, b = m.groups(); c = "(int32_t)" if k[0] == "s" else ""
        return "int", f"{val(d)} = {c}{val(a)} {'<' if k.endswith('min') else '>'} {c}{val(b)} ? {val(a)} : {val(b)};"
    m = re.match(R + r" = ([us])extra\((\w+), p:(\d+), l:(\d+)\)$", t)
    if m:
        d, k, a, p, l = m.groups(); p, l = int(p), int(l)
        return "int", f"{val(d)} = ({val(a)} >> {p}) & {(1 << l) - 1}u;" if k == "u" else f"{val(d)} = (uint32_t)((int32_t)({val(a)} << {32 - p - l}) >> {32 - l});"
    m = re.match(R + r" <= insert\((\w+), p:(\d+), l:(\d+)\)$", t)
    if m: d, a, p, l = m.groups(); k = (1 << int(l)) - 1; return "int", f"{val(d)} = ({val(d)} & ~({k}u << {p})) | (({val(a)} & {k}u) << {p});"
    m = re.match(R + r" = (r\d+)\.(b0|l|h) \((u|s)\)$", t)
    if m:
        c = {("b0", "u"): "(uint8_t){}", ("b0", "s"): "(uint32_t)(int32_t)(int8_t){}", ("l", "u"): "(uint16_t){}", ("l", "s"): "(uint32_t)(int32_t)(int16_t){}",
             ("h", "u"): "{} >> 16", ("h", "s"): "(uint32_t)((int32_t){} >> 16)"}[(m[3], m[4])]
        return "int", f"{val(m[1])} = {c.format(m[2])};"
    m = re.match(R + r" = (\S+) (/|%) (\S+) \((u|s)\)$", t)
    if m: c = "(int32_t)" if m[5] == "s" else ""; return "idiv", f"{val(m[1])} = (uint32_t)({c}{val(m[2])} {m[3]} {c}{val(m[4])});"
    m = re.match(r"(r\d+_r\d+) = (\S+) \* (\S+) \((u|s)\)$", t)
    if m: c = "(uint64_t)" if m[4] == "u" else "(uint64_t)(int64_t)(int32_t)"; return "mul", setp(m[1], f"{c}{val(m[2])} * {c}{val(m[3])}")
    m = re.match(r"(r\d+_r\d+) ([-+])= (\S+) \* (\S+) \((u|s)\)$", t)
    if m: c = "(uint64_t)" if m[5] == "u" else "(uint64_t)(int64_t)(int32_t)"; return "mul", setp(m[1], f"{pair(m[1])} {m[2]} {c}{val(m[3])} * {c}{val(m[4])}")
    m = re.match(r"(r\d+_r\d+) = (r\d+_r\d+) / (\S+) \(u\)$", t)
    if m: return "idiv", setp(m[1], f"{pair(m[2])} / {val(m[3])}")
    m = re.match(r"(r\d+_r\d+) = (r\d+_r\d+) / (\S+) \(s\)$", t)
    if m: return "idiv", setp(m[1], f"(uint64_t)((int64_t){pair(m[2])} / (int64_t)(int32_t){val(m[3])})")
    m = re.match(R + r" = sat16\((\w+)\) \(u\)$", t)
    if m: return "int", f"{val(m[1])} = {val(m[2])} > 65535u ? 65535u : {val(m[2])};"
    m = re.match(r"(r\d+_r\d+) (<<|>>)= (\S+)$", t)
    if m: return "int", setp(m[1], f"{pair(m[1])} {m[2]} ({val(m[3])} & 63u)")
    m = re.match(r"(r\d+_r\d+) = (r\d+_r\d+)$", t)
    if m: return "int", setp(m[1], pair(m[2]))
    m = re.match(r"(r\d+_r\d+) = (-?\w+)$", t)
    if m: return "int", setp(m[1], f"(uint64_t)(int64_t){int(m[2], 0)}")
    m = re.match(R + r" = (\S+) (&|\||\^) \((\S+) << (r\d+)\)$", t)
    if m: return "int", f"{val(m[1])} = {val(m[2])} {m[3]} SHL({val(m[4])}, {m[5]});"
    m = re.match(R + r" = (\S+) & ~(\S+)$", t)
    if m: return "int", f"{val(m[1])} = {val(m[2])} & ~{val(m[3])};"
    m = re.match(R + r" = ~(r\d+)$", t)
    if m: return "int", f"{val(m[1])} = ~{m[2]};"
    m = re.match(R + r" = abs\((r\d+)\)$", t)
    if m: return "int", f"{val(m[1])} = (int32_t){m[2]} < 0 ? 0u - {m[2]} : {m[2]};"
    m = re.match(R + r" = clz\((r\d+)\)$", t)
    if m: return "int", f"{val(m[1])} = {m[2]} ? (uint32_t)__builtin_clz({m[2]}) : 32u;"
    m = re.match(R + r" = (\S+) <> (\S+)$", t)
    if m: return "int", f"{val(m[1])} = ROR({val(m[2])}, {val(m[3])});"
    SH = {"<<": "SHL", ">>": "SHR", ">>>": "SAR"}
    m = re.match(R + r" = (\S+) (<<|>>>|>>) (\S+)$", t) or re.match(R + r" ()(<<|>>>|>>)= (\S+)$", t)
    if m: return "int", f"{val(m[1])} = {SH[m[3]]}({val(m[2] or m[1])}, {val(m[4])});"
    if re.match(R + r" = psr$", t): return "int", t.split()[0] + " = PSR;"
    m = re.match(R + r" = (\S+) (\+|\||&|\^|\*|-) (\S+)$", t) or re.match(R + r" ()(\+|\||&|\^|\*|-)= (\S+)$", t)
    if m: return "mul" if m[3] == "*" else "int", f"{val(m[1])} = {val(m[2] or m[1])} {m[3]} {val(m[4])};"
    m = re.match(R + r" = (\S+)$", t)
    if m: return "int", f"{val(m[1])} = {val(m[2])};"
    raise ValueError(t)

# sums and differences of 64 bits, a word at a time: the carry of the one before (of a difference: 1 for none borrowed), and for a
# comparison the status after it (psr: bit 0 overflow, 1 carry, 2 zero, 3 sign). Worked out only where one that uses them comes soon after
def carried(t):
    m = re.match(R + r" = (\S+) ([-+]) (\S+)( \+ c| - !c)?$", t) or re.match(R + r" ()([-+])= (\S+)()$", t)
    if not m: return None
    d, a, o, b, more = m.groups(); a = val(a or d); b = val(b); c = "CARRY" if more else "1u" if o == "-" else "0u"
    return f"{{ uint32_t x_ = {a}, y_ = {'~' if o == '-' else ''}({b}); uint64_t s_ = (uint64_t)x_ + y_ + {c}; uint32_t z_ = (uint32_t)s_; {val(d)} = z_; CARRY = (uint32_t)(s_ >> 32); PSR = (z_ >> 31) << 3 | (uint32_t)!z_ << 2 | CARRY << 1 | ((x_ ^ z_) & (y_ ^ z_)) >> 31; }}"
USES = re.compile(r" \+ c( #)?$| - !c( #)?$| = psr( #)?$")
# What an instruction costs, in cycles, as measured on a real FM-1 (2026-12-30; 360 MHz, code and data in RAM): a whole number added or
# moved 1, a word read 2, written 1 (1.5 after another), floats: sum and product 2, each waiting for the one before or not, both in one
# (r0 += r1 * r2) 4: no faster; converted, compared 1; a division 4. A whole product 3. A branch taken 6, a jump 9, a call and its return
# 14. An operation and the memory in the same cycle (#): the longer of the two. The code itself is read at 2.75 bytes a cycle: instructions of
# 32 bits that take 1 cycle come at 1.47, of 48 at 2.2. (Not measured: a whole division, 12.) A line of the flash window not in its cache: 253, not counted.
COST = {"int": 1, "mul": 3, "load": 2, "store": 1, "fadd": 2, "fmul": 2, "fmac": 4, "fcvt": 1, "fdiv": 4, "idiv": 12, "br": 1, "jump": 9, "call": 7, "ret": 7, "cond": 1, "bad": 0}
KIND = list(COST)
FETCH, AHEAD = 1 / 2.75, 8                                # (cycles a byte; how many bytes may wait, read ahead)
class clock:                                             # a run's cycles, its instructions' and its bytes' together
    now = fed = 0.0; wrote = False
    def __init__(s): s.run = [0.0]
    def begin(s, fresh):                                 # (fresh: come to by a branch)
        s.run.append(0.0)
        if fresh: s.fed = s.now; s.wrote = False
    def step(s, cost, size, store):
        t = s.now; s.fed = max(s.fed, t - AHEAD * FETCH) + size * FETCH
        s.now = max(t + cost + (0.5 if store and s.wrote else 0), s.fed); s.wrote = store; s.run[-1] += s.now - t
ck = clock()
labels = {tgt(a, b, t) for a, b, t in ins if "goto " in t and "<" in t} | {x for k, e in tables.items() for x in e}
body, runs, cur, bad = {}, [], None, 0                    # runs: (function, {kind: how many}, text), counted when run
def begin(k, fresh=False): runs.append([cur, {}, k]); ck.begin(fresh); return f"N({len(runs) - 1});"
ck.run.clear()
block = other = 0; first = None                                         # (a condition's instructions left, then its else's: bits 6-7, 4-5 of its last byte)
for i, (a, b, t) in enumerate(ins):
    if a in funcs: cur = a; body[cur] = [begin(a, True)]
    if cur is None: continue
    B = body[cur]
    if a in labels: B.append(f"L{a:x}: {begin(a, True)}")
    def count(k, n=1):
        c = runs[-1][1]; c[k] = c.get(k, 0) + n
    m = re.match(r"(ifs?|iff) \((.*)\) \{$", t)
    if m:
        count("cond"); ck.step(COST["cond"], len(b), False); block, other = (b[3] >> 6) + 1, b[3] >> 4 & 3; B.append(f"if ({cond(m[2], m[1])}) {{ {begin(a)}   /* {t} */"); continue
    par = t.endswith(" #")                               # (this one and the next at once)
    if par: t = t[:-2]
    c = carried(t) if USES.search(t) or any(USES.search(x[2]) for x in ins[i + 1:i + 9]) else None
    try: k, c = ("int", c) if c else one(a, b, t)
    except ValueError as e: k, c = "bad", f"BAD(0x{a:x}u);"; bad += 1; print(f"{a:x} in {funcs[cur]}: {t}", file=sys.stderr)
    if par:
        if first or a + len(b) in labels: raise SystemExit(f"{a:x}: a pair cut in two")
        first = (a, b, t, k, c); count(k); continue
    m = re.match(r"(push|pop|ret)(\d+)$", k)
    if m:
        count("store" if m[1] == "push" else "load", int(m[2]))
        if m[1] == "ret": count("ret")
        for n in range(int(m[2])): ck.step(COST["store" if m[1] == "push" else "load"], 0 if n else len(b), m[1] == "push")
        if m[1] == "ret": ck.step(COST["ret"], 0, False)
    else:
        count(k); n = len(b); w = COST[k]
        if first: w = max(w, COST[first[3]]); n += len(first[1])
        ck.step(w, n, k == "store" and not first)
    if first:                                            # the second reads the registers as they were before the first; both writing one: the first's stays
        if k not in ("load", "store") or len(b) != 2: raise SystemExit(f"{a:x}: {t}: not the second of a pair")
        w = sorted(set(re.findall(r"\b(r\d+) [-+*|&^]?= ", first[4])))
        c = "{ uint32_t " + ", ".join(f"o{x} = {x}, n{x}" for x in w) + f"; {first[4]} " + " ".join(f"n{x} = {x}; {x} = o{x};" for x in w) + f" {c} " + " ".join(f"{x} = n{x};" for x in w) + " }"
        t = f"{first[2]} # {t}"; first = None
    B.append(f"{c}   /* {a:x} {t} */")
    if k == "br" and not block: B.append(begin(a))
    if block:
        block -= 1
        if not block: B.append(("} else { " if other else "} ") + begin(a + len(b))); block, other = other, 0
HDR = r'''/* made by tools/cost/fm1sim.py */
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#pragma GCC diagnostic ignored "-Wunused-label"
extern uint32_t r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11, r12, r13, r14, r15, SP, CARRY, PSR; extern uint8_t M[]; extern uint64_t CY, TK, C[];
extern const uint32_t W[];
#define N(k) (C[k]++, CY += W[k])   /* (CY: hundredths of a cycle) */
#define T (TK++, CY += 500)
#define MSIZE 0x1000000u
static inline void at(uint32_t a, uint32_t n) { if (a < 0x1000u || a + n > MSIZE || (a & (n - 1u))) { fprintf(stderr, "fm1sim: a bad address %08x (%u bytes)\n", a, n); abort(); } }
static inline uint32_t R32(uint32_t a) { uint32_t v; at(a, 4); memcpy(&v, M + a, 4); return v; }
static inline uint32_t R16(uint32_t a) { uint16_t v; at(a, 2); memcpy(&v, M + a, 2); return v; }
static inline uint32_t R8(uint32_t a) { at(a, 1); return M[a]; }
static inline void W32(uint32_t a, uint32_t v) { at(a, 4); memcpy(M + a, &v, 4); }
static inline void W16(uint32_t a, uint32_t v) { uint16_t h = (uint16_t)v; at(a, 2); memcpy(M + a, &h, 2); }
static inline void W8(uint32_t a, uint32_t v) { at(a, 1); M[a] = (uint8_t)v; }
static inline float F(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static inline uint32_t U(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static inline int UN(float a, float b) { return a != a || b != b; }
static inline uint32_t FTOI(float f) { return f != f ? 0u : f >= 2147483648.0f ? 0x7FFFFFFFu : f <= -2147483648.0f ? 0x80000000u : (uint32_t)(int32_t)f; }
static inline uint32_t FTOU(float f) { return !(f > 0.0f) ? 0u : f >= 4294967296.0f ? 0xFFFFFFFFu : (uint32_t)f; }
static inline float FLOOR(float f) { return __builtin_floorf(f); }
static inline uint32_t FMIN(uint32_t a, uint32_t b) { float x = F(a), y = F(b); return y != y && x == x ? a : x != x ? b : x < y ? a : x > y ? b : (a >> 31) ? a : b; }
static inline uint32_t FMAX(uint32_t a, uint32_t b) { float x = F(a), y = F(b); return y != y && x == x ? a : x != x ? b : x > y ? a : x < y ? b : (a >> 31) ? b : a; }
static inline uint32_t SHL(uint32_t a, uint32_t n) { return n > 31u ? 0u : a << n; }
static inline uint32_t SHR(uint32_t a, uint32_t n) { return n > 31u ? 0u : a >> n; }
static inline uint32_t ROR(uint32_t a, uint32_t n) { n &= 31u; return n ? a >> n | a << (32u - n) : a; }
static inline uint32_t SAR(uint32_t a, uint32_t n) { return (uint32_t)((int32_t)a >> (n > 31u ? 31u : n)); }
void CALL(uint32_t a);
__attribute__((noreturn)) static inline void BAD(uint32_t a) { fprintf(stderr, "fm1sim: an instruction it does not know, at %x\n", a); abort(); }
'''
with open(out + ".h", "w") as o:
    o.write(HDR)
    for a in starts: o.write(f"void F{a:x}(void);\n")
hook = {"sim_clock": "r0 = (uint32_t)(CY / 100);", "sim_arg": "{ extern int ARG; r0 = (uint32_t)ARG; }", "sim_putc": "putchar((int)r0);", "sim_exit": "fflush(stdout); exit((int)r0);"}
fl = [a for a in starts if a in body]; share = [[] for _ in range(parts)]; size = [0] * parts
for a in sorted(fl, key=lambda x: -len(body[x])): k = size.index(min(size)); share[k].append(a); size[k] += len(body[a])
h = out.split("/")[-1] + ".h"
for k in range(parts):
    with open(f"{out}{k}.c", "w") as o:
        o.write(f'#include "{h}"\n')
        for a in share[k]:
            o.write(f"void F{a:x}(void)   /* {funcs[a]} */\n{{\n")
            o.write("    " + hook[funcs[a]] + "\n" if funcs[a] in hook else "    " + "\n    ".join(body[a]) + "\n")
            o.write("}\n")
        if not k:
            o.write("uint32_t r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11, r12, r13, r14, r15, SP, CARRY, PSR; uint8_t M[MSIZE + 64]; uint64_t CY, TK, C[%d];\n" % len(runs))
            o.write("const uint32_t W[] = { " + ", ".join(str(round(100 * x)) for x in ck.run) + " };\n")
            o.write("void CALL(uint32_t a)\n{\n    switch (a) {\n" + "".join(f"    case 0x{a:x}u: F{a:x}(); return;\n" for a in fl) + "    }\n    fprintf(stderr, \"fm1sim: a call to %x\\n\", a); abort();\n}\n")
            o.write("const struct { const char *n; uint32_t a; } FN[] = { " + ", ".join(f'{{ "{funcs[a]}", {a} }}' for a in fl) + ", { 0, 0 } };\n")
            o.write("const char *const KINDS[] = { " + ", ".join(f'"{x}"' for x in KIND) + ", 0 };\n")
            o.write("const struct { uint32_t f, at; uint8_t k[%d]; } RUN[] = { " % len(KIND) + ", ".join("{ %d, %d, { %s } }" % (f_, at_, ", ".join(str(min(255, c.get(x, 0))) for x in KIND)) for f_, c, at_ in runs) + " };\nconst int NRUN = %d, NKIND = %d;\n" % (len(runs), len(KIND)))
            o.write("const struct { uint32_t va, off, n; } SEG[] = { " + ", ".join(f"{{ {va}, {off}, {size_} }}" for n, va, off, size_, fl_ in secs if "A" in fl_) + ", { 0, 0, 0 } };\n")
print(f"fm1sim: {len(ins)} instructions, {len(fl)} functions, {len(runs)} runs; {bad} not known")
