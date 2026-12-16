# cython: language_level=3
"""
The face of Quanta towards C: main.c calls the `cdef public` functions below, declared in
the quanta.h header that Cython writes next to quanta.c. Everything else is ordinary
Cython: commands, result formatting, help.

Output goes through a sink, a C function pointer that main.c passes in, so this module
never touches the terminal: C draws, Cython thinks.
"""
from libc.stdint cimport uint64_t
from libc.string cimport strlen
import sys
import traceback
from fractions import Fraction

import qexpr
import qnum
import qplot
import qbench
from qexpr cimport Env, Node, FNode, compile_float
from qexpr import QuantaError, UserFunc, BUILTINS, SPECIAL, CONSTANTS, CONSTANT_DOCS

cdef extern from "host.h":
    ctypedef void (*quanta_sink)(void *ctx, int style, const char *text)
    enum quanta_style:
        QS_PLAIN, QS_RESULT, QS_EXACT, QS_APPROX, QS_DIM, QS_ERROR, QS_ACCENT, QS_TITLE,
        QS_GOOD, QS_PLOT1, QS_PLOT2, QS_PLOT3
    enum quanta_token:
        QT_SPACE, QT_NUMBER, QT_NAME, QT_FUNC, QT_CONST, QT_VAR, QT_OP, QT_PAREN, QT_COMMAND,
        QT_ERROR
    enum quanta_action:
        QA_CONTINUE, QA_QUIT, QA_CLEAR
    uint64_t host_now_ns()

cdef extern from "term.h":
    enum: TERM_PROMPT_COLUMNS

cdef Env ENV = Env()
sys.set_int_max_str_digits(0)   # int_text() limits what is printed instead

COMMANDS = {
    "help": ":help [name]  this overview, or one function",
    "vars": ":vars  variables and your functions",
    "del": ":del name  forget a variable or function",
    "plot": ":plot f(x)[, g(x), h(x)] [from a to b]  Braille plot, with roots",
    "table": ":table f(x) [from a to b] [step s]  exact values",
    "factor": ":factor n  factorization with timings and divisor functions",
    "primes": ":primes [a] b  primes in a range: count, twins, widest gap",
    "bench": ":bench [n]  the same loop interpreted, compiled and typed",
    "prec": ":prec n  significant digits of approximations (5 to 100)",
    "clear": ":clear  clear the screen",
    "quit": ":quit  leave (or Ctrl-D)",
}
PLOT_STYLES = (QS_PLOT1, QS_PLOT2, QS_PLOT3)
FACTOR_BUDGET = 15     # seconds :factor spends on a composite before giving up


cdef class Out:
    """The C sink, as methods that take Python strings."""
    cdef quanta_sink sink
    cdef void *ctx
    cdef public int width

    cdef void put(self, int style, str text):
        data = text.encode("utf-8", "replace")
        self.sink(self.ctx, style, data)

    cdef void line(self, int style, str text):
        self.put(style, text + "\n")

    cdef void words(self, int style, list words, int indent):
        """Words joined by spaces, broken into lines between words."""
        cdef int room = max(self.width - indent - 1, 8)
        pad = " " * indent
        line = ""
        for w in words:
            if line and len(line) + 1 + len(w) > room:
                self.line(style, pad + line)
                line = w
            else:
                line = line + " " + w if line else w
        if line:
            self.line(style, pad + line)

    cdef void wrapped(self, int style, str text, int indent):
        """text broken into lines of the terminal's width, each indented."""
        cdef int room = max(self.width - indent - 1, 8)
        pad = " " * indent
        while len(text) > room:
            self.line(style, pad + text[:room])
            text = text[room:]
        self.line(style, pad + text)


cdef Out make_out(quanta_sink sink, void *ctx, int width):
    cdef Out out = Out.__new__(Out)
    out.sink = sink
    out.ctx = ctx
    out.width = max(width, 20)
    return out


cdef int style_of(str kind):
    if kind == "exact":
        return QS_EXACT
    if kind == "approx":
        return QS_APPROX
    if kind == "text":
        return QS_ACCENT
    return QS_DIM


cdef void show_value(Out out, object value, str prefix=""):
    parts = qexpr.describe(value, ENV.prec)
    text = prefix + "".join(t for _, t in parts)
    if len(text) + 2 > out.width:
        # Long values (big integers) wrap; the approximation goes on its own line.
        kind, first = parts[0]
        if prefix:
            out.line(QS_DIM, "  " + prefix.rstrip())
        out.wrapped(style_of(kind), first, 2)
        for kind, t in parts[1:]:
            out.wrapped(style_of(kind), t.strip(), 4)
        return
    out.put(QS_PLAIN, "  ")
    if prefix:
        out.put(QS_DIM, prefix)
    for kind, t in parts:
        out.put(style_of(kind), t)
    out.put(QS_PLAIN, "\n")


cdef void show_error(Out out, object error):
    pos = getattr(error, "pos", -1)
    end = getattr(error, "end", -1)
    if pos >= 0:
        width = max(end - pos, 1)
        out.line(QS_ERROR, " " * (TERM_PROMPT_COLUMNS + pos) + "^" + "~" * (width - 1))
    out.line(QS_ERROR, "  " + str(error))
    inner = getattr(error, "inner", None)
    if inner:
        out.line(QS_DIM, "  " + inner)


def split_words(str text, keywords=("from", "to", "step")):
    """
    Splits command arguments at top-level commas and keywords:
    "sin(x), cos(x) from -pi to pi" -> (["sin(x)", "cos(x)"], {"from": "-pi", "to": "pi"}).
    """
    toks = qexpr.lex(text, True)
    depth = 0
    pieces = []
    named = {}
    current = None      # keyword being read, None for positional pieces
    start = 0
    def close(int end):
        piece = text[start:end].strip()
        if current is None:
            if piece:
                pieces.append(piece)
        else:
            named[current] = piece
    for kind, tok, s, e in toks:
        if kind == "op" and tok == "(":
            depth += 1
        elif kind == "op" and tok == ")":
            depth -= 1
        elif depth == 0 and kind == "op" and tok == "," and current is None:
            close(s)
            start = e
        elif depth == 0 and kind == "name" and tok in keywords:
            close(s)
            current = tok
            start = e
        elif kind == "end":
            close(s)
    return pieces, named


cdef object eval_text(str text, str what="value"):
    """An expression from a command argument."""
    kind = qexpr.parse(text, ENV)
    if kind[0] != "expr":
        raise QuantaError("%s must be an expression" % what)
    return (<Node>kind[1]).ev(ENV)


cdef double eval_real(str text, str what):
    v = eval_text(text, what)
    if type(v) in (complex, str):
        raise QuantaError("%s must be a real number" % what)
    return float(v)


cdef int command(Out out, str name, str rest) except -1:
    rest = rest.strip()
    if name in ("q", "quit", "exit"):
        return QA_QUIT
    if name == "clear":
        return QA_CLEAR
    if name == "help":
        show_help(out, rest)
    elif name == "vars":
        show_vars(out)
    elif name == "del":
        for target in rest.replace(",", " ").split():
            if ENV.vars.pop(target, None) is None and ENV.funcs.pop(target, None) is None:
                raise QuantaError("nothing called '%s'" % target)
            out.line(QS_DIM, "  forgot " + target)
    elif name == "prec":
        digits = int(eval_real(rest or "24", "the digit count"))
        if not 5 <= digits <= 100:
            raise QuantaError("choose 5 to 100 digits")
        ENV.prec = digits
        out.line(QS_DIM, "  approximations now show %d significant digits" % digits)
    elif name == "plot":
        cmd_plot(out, rest)
    elif name == "table":
        cmd_table(out, rest)
    elif name == "factor":
        cmd_factor(out, rest)
    elif name == "primes":
        cmd_primes(out, rest)
    elif name == "bench":
        cmd_bench(out, rest)
    else:
        raise QuantaError("unknown command :%s (try :help)" % name)
    return QA_CONTINUE


cdef void show_help(Out out, str topic) except *:
    if topic:
        topic = topic.lstrip(":")
        spec = BUILTINS.get(topic) or SPECIAL.get(topic)
        if spec is not None:
            out.line(QS_ACCENT, "  " + spec[3])
            out.wrapped(QS_PLAIN, spec[4], 4)
            return
        if topic in CONSTANT_DOCS:
            out.line(QS_ACCENT, "  " + topic)
            out.wrapped(QS_PLAIN, CONSTANT_DOCS[topic], 4)
            return
        if topic in COMMANDS:
            out.wrapped(QS_PLAIN, COMMANDS[topic], 2)
            return
        raise QuantaError("no help for '%s'" % topic)
    out.line(QS_TITLE, "  Numbers")
    out.wrapped(QS_PLAIN, "12  1_000_000  0x1f  0b1010  0.1 (exact: 1/10)  2.5e-3  3/4  2i", 4)
    out.line(QS_TITLE, "  Operators")
    out.wrapped(QS_PLAIN, "+ - * / // %  ^ or **  n!  implicit: 2pi, 3(x+1)", 4)
    out.line(QS_TITLE, "  Names")
    out.wrapped(QS_PLAIN, "x = 3   f(x) = x^2 + 1   f(4)   ans is the last result", 4)
    out.wrapped(QS_PLAIN, "constants: " + ", ".join(k for k in CONSTANTS if k != "π"), 4)
    out.line(QS_TITLE, "  Functions  (:help name for details)")
    out.words(QS_ACCENT, sorted(BUILTINS), 4)
    out.words(QS_ACCENT, sorted(SPECIAL), 4)
    out.line(QS_TITLE, "  Commands")
    for text in COMMANDS.values():
        out.wrapped(QS_PLAIN, text, 4)
    out.line(QS_TITLE, "  Keys")
    out.wrapped(QS_PLAIN, "Tab completes  ↑↓ history (prefix search)  Ctrl-A/E start/end  "
                          "Ctrl-W/U/K delete word/start/end  Ctrl-L clear  Ctrl-C stops a computation", 4)


cdef void show_vars(Out out) except *:
    if not ENV.vars and not ENV.funcs:
        out.line(QS_DIM, "  nothing defined yet: try x = 2/3 or f(x) = x^2 - 2")
        return
    for name in sorted(ENV.vars):
        show_value(out, ENV.vars[name], name + " = ")
    for name in sorted(ENV.funcs):
        f = ENV.funcs[name]
        out.put(QS_PLAIN, "  ")
        out.put(QS_ACCENT, "%s(%s)" % (name, ", ".join(f.params)))
        out.put(QS_DIM, " = ")
        out.line(QS_PLAIN, f.source)


cdef void cmd_plot(Out out, str rest) except *:
    exprs, named = split_words(rest)
    if not exprs:
        raise QuantaError("plot what? :plot sin(x)/x from -20 to 20")
    if len(exprs) > 3:
        raise QuantaError("at most three curves")
    a = eval_real(named.get("from", "-10"), "from")
    b = eval_real(named.get("to", "10"), "to")
    if not a < b:
        raise QuantaError("the range must go from a smaller to a larger number")
    fns = []
    for text in exprs:
        kind = qexpr.parse(text, ENV)
        if kind[0] != "expr":
            raise QuantaError("plot takes expressions in x")
        fns.append(compile_float(<Node>kind[1], ENV, "x"))
    cdef int label = 9
    cdef int cols = max(out.width - label - 2, 16)
    cdef int rows = max(min(cols // 3, 18), 8)
    lines, ymin, ymax, samples = qplot.plot(fns, a, b, cols, rows)
    out.put(QS_PLAIN, "  ")
    for k, text in enumerate(exprs):
        out.put(PLOT_STYLES[k], "■ ")
        out.put(QS_PLAIN, text + "   ")
    out.put(QS_PLAIN, "\n")
    zero_row = int(ymax / (ymax - ymin) * len(lines) * 4) // 4 if ymin < 0 < ymax else -1
    for i, line in enumerate(lines):
        if i == 0:
            tag = qplot.nice_number(ymax)
        elif i == len(lines) - 1:
            tag = qplot.nice_number(ymin)
        elif i == zero_row:
            tag = "0"
        else:
            tag = ""
        out.put(QS_DIM, tag.rjust(label - 1)[: label - 1] + " ")
        for who, text in line:
            out.put(PLOT_STYLES[who] if who >= 0 else QS_DIM, text)
        out.put(QS_PLAIN, "\n")
    left = qplot.nice_number(a)
    right = qplot.nice_number(b)
    out.line(QS_DIM, " " * label + left + right.rjust(cols - len(left)))
    # Roots: sign changes between samples, refined with Brent's method.
    for k, values in enumerate(samples):
        roots = []
        n = len(values)
        for j in range(1, n):
            y0, y1 = values[j - 1], values[j]
            if y0 == y0 and y1 == y1 and y0 * y1 < 0 and abs(y0 - y1) < (ymax - ymin):
                x0 = a + (j - 0.5) * (b - a) / n
                x1 = a + (j + 0.5) * (b - a) / n
                try:
                    r = qexpr.find_root(fns[k], x0, x1)
                except ValueError:
                    continue
                # A pole also changes sign (tan at pi/2): keep only real zeros.
                if abs(qexpr.value_at(fns[k], r)) <= 1e-6 * (ymax - ymin):
                    roots.append(r)
            elif y1 == 0:
                roots.append(a + (j + 0.5) * (b - a) / n)
            if len(roots) > 8:
                break
        if roots:
            out.put(QS_DIM, "  roots of ")
            out.put(PLOT_STYLES[k], exprs[k])
            shown = ", ".join(qexpr.float_text(r, 10) for r in roots[:8])
            out.line(QS_DIM, ": " + shown + (" …" if len(roots) > 8 else ""))


cdef void cmd_table(Out out, str rest) except *:
    exprs, named = split_words(rest)
    if len(exprs) != 1:
        raise QuantaError("table one expression in x: :table x^2/3 from 0 to 2 step 1/4")
    kind = qexpr.parse(exprs[0], ENV)
    if kind[0] != "expr":
        raise QuantaError("table takes an expression in x")
    node = <Node>kind[1]
    a = eval_text(named.get("from", "-5"), "from")
    b = eval_text(named.get("to", "5"), "to")
    step = eval_text(named.get("step", "1"), "step")
    for v in (a, b, step):
        if type(v) in (complex, str):
            raise QuantaError("from, to and step must be real numbers")
    if step <= 0:
        raise QuantaError("step must be positive")
    count = int((b - a) / step) + 1
    if count > 500:
        raise QuantaError("that is %d rows; the limit is 500" % count)
    saved = ENV.vars.get("x")
    rows = []
    try:
        x = a
        while x <= b:
            ENV.vars["x"] = x
            try:
                y = node.ev(ENV)
                rows.append((x, qexpr.describe(y, min(ENV.prec, 16))))
            except QuantaError as e:
                rows.append((x, [("error", str(e))]))
            x = qexpr.norm_py(x + step)
            qnum.check_interrupt_py()
    finally:
        if saved is None:
            ENV.vars.pop("x", None)
        else:
            ENV.vars["x"] = saved
    xs = [qexpr.describe_short(x) for x, _ in rows]
    w = max(len(t) for t in xs + ["x"])
    out.put(QS_DIM, "  " + "x".rjust(w) + " │ ")
    out.line(QS_ACCENT, exprs[0])
    out.line(QS_DIM, "  " + "─" * w + "─┼─" + "─" * max(len(exprs[0]), 8))
    for xt, (_, parts) in zip(xs, rows):
        out.put(QS_DIM, "  " + xt.rjust(w) + " │ ")
        for kind, t in parts:
            out.put(QS_ERROR if kind == "error" else style_of(kind), t)
        out.put(QS_PLAIN, "\n")


cdef void cmd_factor(Out out, str rest) except *:
    n = eval_text(rest, "n")
    if type(n) is not int:
        raise QuantaError("factor needs a whole number")
    cdef uint64_t t0 = host_now_ns()
    sign, factors, leftover, stats = qnum.factorize(n, FACTOR_BUDGET)
    seconds = (host_now_ns() - t0) / 1e9
    text = qexpr.format_factors(sign, factors, leftover)
    out.wrapped(QS_EXACT, text, 2)
    if len(factors) == 1 and list(factors.values())[0] == 1 and leftover == 1:
        prime, proven = qnum.primality(abs(n))
        out.line(QS_GOOD, "  prime" + ("" if proven else " (Baillie-PSW: no known exception)"))
    detail = "%.3f s · trial division %d · rho 64-bit %d · p-1 %d · rho big %d" % (
        seconds, stats["trial"], stats["rho64"], stats["pm1"], stats["rho"])
    out.wrapped(QS_DIM, detail.strip(), 2)
    if stats["probable"]:
        out.line(QS_DIM, "  some factors are probable primes (Baillie-PSW)")
    if leftover != 1:
        out.wrapped(QS_ERROR, "(%s) is composite but was not split within %d s" % (qexpr.describe_short(leftover), FACTOR_BUDGET), 2)
        return
    if abs(n) > 1:
        phi, sigma, tau, mu = qnum.divisor_functions(abs(n))
        out.wrapped(QS_DIM, "φ = %s   σ = %s   τ = %s   μ = %d" % (
            qexpr.describe_short(phi), qexpr.describe_short(sigma), tau, mu), 2)


cdef void cmd_primes(Out out, str rest) except *:
    # :primes 100   :primes 10^9, 10^9 + 1000   :primes 10^9 10^9+1000   :primes from a to b
    pieces, named = split_words(rest)
    if "to" in named:
        pieces = [named.get("from") or (pieces[0] if pieces else "0"), named["to"]]
    elif len(pieces) == 1 and len(rest.split()) == 2:
        pieces = rest.split()
    if len(pieces) == 1:
        a, b = 0, eval_text(pieces[0], "b")
    elif len(pieces) == 2:
        a, b = eval_text(pieces[0], "a"), eval_text(pieces[1], "b")
    else:
        raise QuantaError(":primes 100  or  :primes 10^9, 10^9 + 1000")
    if type(a) is not int or type(b) is not int:
        raise QuantaError("the range needs whole numbers")
    cdef uint64_t t0 = host_now_ns()
    count, found, twins, gap = qnum.primes_in(a, b, 400)
    seconds = (host_now_ns() - t0) / 1e9
    out.line(QS_EXACT, "  %d primes in [%d, %d]" % (count, a, b))
    out.line(QS_DIM, "  %d twin pairs · widest gap %d after %d · %.3f s" % (twins, gap[0], gap[1], seconds))
    if found:
        out.words(QS_ACCENT, [str(p) for p in found] + (["…"] if count > len(found) else []), 2)


cdef void cmd_bench(Out out, str rest) except *:
    limit = int(eval_real(rest, "n")) if rest else 100_000
    if not 1_000 <= limit <= 50_000_000:
        raise QuantaError("choose n from 1000 to 50 000 000")
    out.line(QS_TITLE, "  Longest Collatz chain below %d, three ways" % limit)
    results = []
    for label, fn in qbench.variants():
        out.put(QS_DIM, "  %-24s" % label)
        seconds, answer = qbench.run_variant(fn, limit)
        results.append((label, seconds, answer))
        out.line(QS_PLAIN, "%8.3f s" % seconds)
    base = results[0][1]
    out.line(QS_PLAIN, "")
    bar_room = max(out.width - 36, 10)
    fastest = max(base / max(r[1], 1e-9) for r in results)
    for label, seconds, _ in results:
        speed = base / max(seconds, 1e-9)
        bar = "█" * max(1, int(bar_room * speed / fastest))
        out.put(QS_DIM, "  %-24s" % label)
        out.put(QS_ACCENT, bar)
        out.line(QS_EXACT, " %.0f×" % speed if speed >= 10 else " %.1f×" % speed)
    answers = {r[2] for r in results}
    steps, n = results[-1][2]
    if len(answers) == 1:
        out.line(QS_GOOD, "  all three agree: n = %d takes %d steps" % (n, steps))
    else:
        out.line(QS_ERROR, "  the variants disagree: %r" % answers)


cdef int run_line(Out out, str text) except -1:
    stripped = text.strip()
    if not stripped:
        return QA_CONTINUE
    word = stripped.split()[0]
    if stripped.startswith(":"):
        name = stripped[1:].split(None, 1)
        return command(out, name[0] if name else "help", name[1] if len(name) > 1 else "")
    if word in ("help", "quit", "exit", "clear", "vars") and stripped == word:
        return command(out, word, "")
    ENV.vars.pop("_error", None)
    cdef uint64_t t0 = host_now_ns()
    parsed = qexpr.parse(text, ENV)
    if parsed[0] == "define":
        _, name, params, body, source = parsed
        ENV.funcs[name] = UserFunc(params, body, source)
        out.put(QS_PLAIN, "  ")
        out.put(QS_ACCENT, "%s(%s)" % (name, ", ".join(params)))
        out.line(QS_DIM, " defined")
        return QA_CONTINUE
    value = (<Node>parsed[2 if parsed[0] == "assign" else 1]).ev(ENV)
    if parsed[0] == "assign":
        ENV.vars[parsed[1]] = value
        show_value(out, value, parsed[1] + " = ")
    else:
        show_value(out, value)
    if type(value) is not str:
        ENV.vars["ans"] = value
    error = ENV.vars.pop("_error", None)
    seconds = (host_now_ns() - t0) / 1e9
    notes = []
    if error is not None:
        notes.append("error estimate %s" % qexpr.float_text(error, 2))
    if seconds > 0.05:
        notes.append("%.2f s" % seconds)
    if notes:
        out.line(QS_DIM, "  (" + ", ".join(notes) + ")")
    return QA_CONTINUE


# ---------------------------------------------------------------------------------------
# The C API (see quanta.h, generated)
# ---------------------------------------------------------------------------------------

cdef public int quanta_run(const char *line, int width, quanta_sink sink, void *ctx) noexcept:
    """Runs one line of input. Returns a quanta_action."""
    cdef Out out = make_out(sink, ctx, width)
    try:
        return run_line(out, line[:strlen(line)].decode("utf-8", "replace"))
    except QuantaError as e:
        show_error(out, e)
    except qnum.Interrupted:
        out.line(QS_DIM, "  interrupted")
    except (MemoryError, RecursionError):
        out.line(QS_ERROR, "  out of memory or too deeply nested")
    except Exception:
        out.line(QS_ERROR, "  internal error:")
        for row in traceback.format_exc().splitlines():
            out.line(QS_DIM, "  " + row)
    return QA_CONTINUE


cdef public void quanta_highlight(const char *line, unsigned char *classes, size_t n) noexcept:
    """One quanta_token per byte of line, for colouring the input as it is typed."""
    cdef size_t k
    for k in range(n):
        classes[k] = QT_SPACE
    try:
        text = line[:n].decode("utf-8", "replace")
        per_char = classify(text)
        k = 0
        for ch, cls in zip(text, per_char):
            for _ in range(len(ch.encode("utf-8"))):
                if k < n:
                    classes[k] = cls
                    k += 1
    except Exception:
        pass


def classify(str text):
    cls = [QT_SPACE] * len(text)
    offset = 0
    body = text
    stripped = text.lstrip()
    if stripped.startswith(":"):
        start = len(text) - len(stripped)
        end = start + 1
        while end < len(text) and not text[end].isspace():
            end += 1
        for k in range(start, end):
            cls[k] = QT_COMMAND
        offset = end
        body = text[end:]
    depth = []
    for kind, tok, s, e in qexpr.lex(body, True):
        s += offset
        e += offset
        if kind == "num":
            c = QT_NUMBER
        elif kind == "name":
            if offset and tok in ("from", "to", "step"):
                c = QT_COMMAND
            elif tok in BUILTINS or tok in SPECIAL or tok in ENV.funcs:
                c = QT_FUNC
            elif tok in CONSTANTS:
                c = QT_CONST
            elif tok in ENV.vars or tok == "ans":
                c = QT_VAR
            else:
                c = QT_NAME
        elif kind == "op" and tok in "()":
            c = QT_PAREN
            if tok == "(":
                depth.append(s)
            elif depth:
                depth.pop()
            else:
                c = QT_ERROR
        elif kind == "op":
            c = QT_OP
        elif kind == "bad":
            c = QT_ERROR
        else:
            continue
        for k in range(s, min(e, len(cls))):
            cls[k] = c
    return cls


cdef public int quanta_complete(const char *line, size_t cursor, quanta_sink sink, void *ctx) noexcept:
    """
    Candidates for the word that ends at byte `cursor`, one per sink call, with QT_FUNC as
    the style for functions (the editor adds "(" after them). Returns the byte offset where
    that word starts.
    """
    try:
        before = line[:cursor].decode("utf-8", "replace")
        start = len(before)
        while start > 0 and (before[start - 1].isalnum() or before[start - 1] == "_"):
            start -= 1
        word = before[start:]
        head = before[:start]
        if head.strip() == ":":
            names = [(c, QT_COMMAND) for c in COMMANDS]
        elif head.lstrip().startswith(":help") and head.strip() == ":help":
            names = [(c, QT_NAME) for c in list(BUILTINS) + list(SPECIAL) + list(COMMANDS)]
        else:
            names = [(c, QT_FUNC) for c in list(BUILTINS) + list(SPECIAL) + list(ENV.funcs)]
            names += [(c, QT_VAR) for c in list(CONSTANTS) + list(ENV.vars) + ["ans"] if c.isascii()]
        seen = set()
        for name, cls in sorted(names):
            if name.startswith(word) and name not in seen and not name.startswith("_"):
                seen.add(name)
                data = name.encode("utf-8")
                sink(ctx, cls, data)
        return len(head.encode("utf-8"))
    except Exception:
        return <int>cursor
