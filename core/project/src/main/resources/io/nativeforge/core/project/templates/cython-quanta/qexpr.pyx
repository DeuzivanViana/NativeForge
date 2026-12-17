# cython: language_level=3, boundscheck=False, wraparound=False, cdivision=True
"""
Expressions for Quanta: a lexer, a Pratt parser, an exact evaluator and a compiler to
typed float trees.

Values stay exact while they can: integers of any size, fractions (0.1 is 1/10, not a
binary float), exact roots. Functions without exact answers (sin, ln) give floats, shown
with "≈". The same tree compiles to FNode objects whose fv() runs without the GIL; plots,
integrals and root finding call those.
"""
from fractions import Fraction
import math
import cmath
import re
from decimal import Decimal, localcontext

from libc.math cimport (sin, cos, tan, asin, acos, atan, atan2, sinh, cosh, tanh, asinh,
                        acosh, atanh, exp, log, log2, log10, sqrt, cbrt, fabs, floor, ceil,
                        round as c_round, tgamma, erf, hypot, pow as c_pow, fmin, fmax,
                        isfinite, NAN, INFINITY, M_PI)

import qnum


class QuantaError(Exception):
    """A mistake in the input or an impossible operation, with where it happened."""

    def __init__(self, message, pos=-1, end=-1):
        super().__init__(message)
        self.pos = pos
        self.end = end


# Results above this many bits are refused before they are computed (about 2.4 million digits).
MAX_BITS = 8_000_000
MAX_FACTORIAL = 100_000
MAX_DEPTH = 200

CONSTANTS = {
    "pi": math.pi, "π": math.pi, "tau": math.tau, "e": math.e,
    "phi": (1 + math.sqrt(5)) / 2, "i": 1j, "inf": math.inf,
}
CONSTANT_DOCS = {
    "pi": "π, the ratio of a circle's circumference to its diameter",
    "tau": "τ = 2π", "e": "Euler's number", "phi": "the golden ratio (1 + √5) / 2",
    "i": "the imaginary unit, i² = -1", "inf": "infinity, for integration bounds",
}


cdef class Env:
    def __init__(self):
        self.vars = {}
        self.funcs = {}
        self.depth = 0
        self.prec = 24


class UserFunc:
    __slots__ = ("params", "body", "source")

    def __init__(self, params, body, source):
        self.params = params
        self.body = body
        self.source = source


# ---------------------------------------------------------------------------------------
# Values
# ---------------------------------------------------------------------------------------

cdef inline bint is_exact(object v):
    return type(v) is int or type(v) is Fraction


cdef object norm(object v):
    t = type(v)
    if t is Fraction:
        return (<object>v).numerator if (<object>v).denominator == 1 else v
    if t is complex:
        # Rounding noise from cmath: e^(i·pi) is -1, not -1 + 1.2e-16i.
        size = abs(v)
        re_part = (<object>v).real
        im_part = (<object>v).imag
        if abs(im_part) <= 1e-15 * size:
            return re_part
        if abs(re_part) <= 1e-15 * size:
            return complex(0.0, im_part)
        return v
    if t is bool:
        return int(v)
    return v


def norm_py(v):
    """norm() for other modules: Fraction(4, 2) -> 2, 3+0j -> 3.0."""
    return norm(v)


cdef object as_real(object v, Node node, str what="value"):
    if type(v) is str:
        raise QuantaError("text can't be used as a number", node.pos, node.end)
    if type(v) is complex:
        raise QuantaError("this %s must be real, not complex" % what, node.pos, node.end)
    return v


cdef object as_int(object v, Node node, str what="argument"):
    v = as_real(v, node, what)
    if type(v) is int:
        return v
    if type(v) is Fraction:
        raise QuantaError("this %s must be a whole number, not %s" % (what, v), node.pos, node.end)
    if type(v) is float and v.is_integer() and abs(v) < 2 ** 53:
        return int(v)
    raise QuantaError("this %s must be a whole number" % what, node.pos, node.end)


cdef long bit_size(object v):
    if type(v) is int:
        return (<object>v).bit_length()
    if type(v) is Fraction:
        return max((<object>v).numerator.bit_length(), (<object>v).denominator.bit_length())
    return 64


def iroot(n, int k):
    """floor(n ** (1/k)) for an integer n >= 0, by Newton's method on integers."""
    if n < 2:
        return n
    x = 1 << ((n.bit_length() + k - 1) // k)
    while True:
        y = ((k - 1) * x + n // x ** (k - 1)) // k
        if y >= x:
            return x
        x = y


cdef object exact_root(object x, int k):
    """The exact k-th root of a rational x, or None when it is irrational."""
    if x < 0:
        if k % 2 == 0:
            return None
        r = exact_root(-x, k)
        return None if r is None else -r
    x = Fraction(x)
    n = iroot(x.numerator, k)
    if n ** k != x.numerator:
        return None
    d = iroot(x.denominator, k)
    if d ** k != x.denominator:
        return None
    return Fraction(n, d)


cdef object power(object a, object b, Node node):
    if is_exact(a) and type(b) is int:
        if b < 0 and a == 0:
            raise QuantaError("division by zero", node.pos, node.end)
        if a not in (0, 1, -1) and bit_size(a) * abs(b) > MAX_BITS:
            digits = int(bit_size(a) * abs(b) * 0.30103)
            raise QuantaError("the result would have about %d digits" % digits, node.pos, node.end)
        return norm(Fraction(a) ** b)
    if is_exact(a) and type(b) is Fraction and b.denominator <= 1000:
        r = exact_root(a, b.denominator)
        if r is not None:
            return power(norm(r), b.numerator, node)
    if type(a) is complex or type(b) is complex or (as_real(a, node) < 0 and not float(b).is_integer()):
        try:
            return norm(complex(a) ** complex(b))
        except ZeroDivisionError:
            raise QuantaError("0 to a negative or complex power", node.pos, node.end)
    try:
        return math.pow(float(a), float(b))
    except OverflowError:
        raise QuantaError("the result is too large for a float", node.pos, node.end)
    except ValueError:
        raise QuantaError("0 to a negative power", node.pos, node.end)


cdef object arith(str op, object a, object b, Node node):
    if type(a) is str or type(b) is str:
        raise QuantaError("text can't be used in arithmetic", node.pos, node.end)
    try:
        if op == "+":
            return norm(a + b)
        if op == "-":
            return norm(a - b)
        if op == "*":
            return norm(a * b)
        if op == "/":
            if is_exact(a) and is_exact(b):
                return norm(Fraction(a) / b)
            return norm(a / b)
        if op == "^":
            return power(a, b, node)
        if type(a) is complex or type(b) is complex:
            raise QuantaError("%s needs real numbers" % op, node.pos, node.end)
        if op == "//":
            return norm(a // b)
        if op == "%":
            return norm(a % b)
    except ZeroDivisionError:
        raise QuantaError("division by zero", node.pos, node.end)
    except OverflowError:
        raise QuantaError("the result is too large for a float", node.pos, node.end)
    raise QuantaError("unknown operator " + op, node.pos, node.end)


cdef object factorial(object v, Node node):
    v = as_real(v, node)
    if type(v) is int or (type(v) is float and v.is_integer()):
        n = int(v)
        if n < 0:
            raise QuantaError("factorial of a negative integer", node.pos, node.end)
        if n > MAX_FACTORIAL:
            raise QuantaError("factorials stop at %d! here" % MAX_FACTORIAL, node.pos, node.end)
        return math.factorial(n) if type(v) is int else float(math.factorial(n)) if n < 171 else math.inf
    try:
        return math.gamma(float(v) + 1)
    except (ValueError, OverflowError):
        raise QuantaError("x! is undefined here", node.pos, node.end)


# ---------------------------------------------------------------------------------------
# Lexer
# ---------------------------------------------------------------------------------------

NUMBER = re.compile(r"0[xX][0-9a-fA-F_]+|0[bB][01_]+|0[oO][0-7_]+|"
                    r"(?:\d[\d_]*(?:\.[\d_]*)?|\.\d[\d_]*)(?:[eE][+-]?\d+)?")
NAME = re.compile(r"[^\W\d]\w*")
OPERATORS = ("**", "//", "+", "-", "*", "/", "%", "^", "!", "(", ")", ",", "=")
# Symbols phone keyboards offer, read as the ASCII operators.
ALIASES = {"×": "*", "·": "*", "÷": "/", "−": "-", "√": "sqrt"}


def lex(str src, bint lenient=False):
    """
    (kind, text, start, end) tuples, kind one of num, name, op, bad, end. With lenient,
    characters that are not part of any token become "bad" tokens instead of an error.
    """
    tokens = []
    cdef Py_ssize_t i = 0, n = len(src)
    while i < n:
        ch = src[i]
        if ch.isspace():
            i += 1
            continue
        m = NUMBER.match(src, i)
        if m and m.end() > i:
            tokens.append(("num", m.group(), i, m.end()))
            i = m.end()
            continue
        if ch in ALIASES:
            alias = ALIASES[ch]
            tokens.append(("name" if alias == "sqrt" else "op", alias, i, i + 1))
            i += 1
            continue
        m = NAME.match(src, i)
        if m:
            tokens.append(("name", m.group(), i, m.end()))
            i = m.end()
            continue
        for op in OPERATORS:
            if src.startswith(op, i):
                tokens.append(("op", "^" if op == "**" else op, i, i + len(op)))
                i += len(op)
                break
        else:
            if not lenient:
                raise QuantaError("unexpected character %r" % ch, i, i + 1)
            tokens.append(("bad", ch, i, i + 1))
            i += 1
    tokens.append(("end", "", n, n))
    return tokens


cdef object parse_number(str text, int start, int end):
    t = text.replace("_", "")
    try:
        if t[:2].lower() in ("0x", "0b", "0o"):
            return int(t, 0)
        m = re.search(r"[eE]([+-]?\d+)$", t)
        if m and abs(int(m.group(1))) > 100_000:
            raise QuantaError("exponent too large", start, end)
        return norm(Fraction(t))
    except ValueError:
        raise QuantaError("malformed number " + text, start, end)


# ---------------------------------------------------------------------------------------
# Syntax tree
# ---------------------------------------------------------------------------------------

cdef class Node:
    cpdef object ev(self, Env env):
        raise NotImplementedError

    cpdef bint mentions(self, frozenset names, Env env):
        return False

    cdef FNode fc(self, Env env, dict bind):
        if not self.mentions(frozenset(bind), env):
            return fconst(self, env)
        raise QuantaError("this can't be computed in floating point", self.pos, self.end)


cdef class Num(Node):
    cdef public object value

    def __init__(self, value, int pos, int end):
        self.value = value
        self.pos = pos
        self.end = end

    cpdef object ev(self, Env env):
        return self.value


cdef class Var(Node):
    cdef public str name

    def __init__(self, str name, int pos, int end):
        self.name = name
        self.pos = pos
        self.end = end

    cpdef object ev(self, Env env):
        v = env.vars.get(self.name)
        if v is not None:
            return v
        if self.name in CONSTANTS:
            return CONSTANTS[self.name]
        if self.name in BUILTINS or self.name in SPECIAL or self.name in env.funcs:
            raise QuantaError("%s is a function: write %s(…)" % (self.name, self.name), self.pos, self.end)
        raise QuantaError("unknown name '%s'" % self.name, self.pos, self.end)

    cpdef bint mentions(self, frozenset names, Env env):
        return self.name in names

    cdef FNode fc(self, Env env, dict bind):
        node = bind.get(self.name)
        if node is not None:
            return node
        return fconst(self, env)


cdef class Neg(Node):
    cdef public Node a

    def __init__(self, Node a, int pos, int end):
        self.a = a
        self.pos = pos
        self.end = end

    cpdef object ev(self, Env env):
        v = self.a.ev(env)
        if type(v) is str:
            raise QuantaError("text can't be negated", self.pos, self.end)
        return norm(-v)

    cpdef bint mentions(self, frozenset names, Env env):
        return self.a.mentions(names, env)

    cdef FNode fc(self, Env env, dict bind):
        if not self.mentions(frozenset(bind), env):
            return fconst(self, env)
        return FNeg(self.a.fc(env, bind))


cdef class Bin(Node):
    cdef public str op
    cdef public Node a, b

    def __init__(self, str op, Node a, Node b, int pos, int end):
        self.op = op
        self.a = a
        self.b = b
        self.pos = pos
        self.end = end

    cpdef object ev(self, Env env):
        return arith(self.op, self.a.ev(env), self.b.ev(env), self)

    cpdef bint mentions(self, frozenset names, Env env):
        return self.a.mentions(names, env) or self.b.mentions(names, env)

    cdef FNode fc(self, Env env, dict bind):
        if not self.mentions(frozenset(bind), env):
            return fconst(self, env)
        return FBin("+-*/^%".index(self.op) if self.op != "//" else 6, self.a.fc(env, bind), self.b.fc(env, bind))


cdef class Fact(Node):
    cdef public Node a

    def __init__(self, Node a, int pos, int end):
        self.a = a
        self.pos = pos
        self.end = end

    cpdef object ev(self, Env env):
        return factorial(self.a.ev(env), self)

    cpdef bint mentions(self, frozenset names, Env env):
        return self.a.mentions(names, env)

    cdef FNode fc(self, Env env, dict bind):
        if not self.mentions(frozenset(bind), env):
            return fconst(self, env)
        return FCall1(<size_t>c_fact, self.a.fc(env, bind))


cdef class Call(Node):
    cdef public str name
    cdef public list args
    cdef public int name_end

    def __init__(self, str name, list args, int pos, int end, int name_end):
        self.name = name
        self.args = args
        self.pos = pos
        self.end = end
        self.name_end = name_end

    cpdef object ev(self, Env env):
        if self.name in SPECIAL:
            return SPECIAL[self.name][2](self, env)
        user = env.funcs.get(self.name)
        if user is not None:
            return call_user(self, user, env)
        spec = BUILTINS.get(self.name)
        if spec is None:
            raise QuantaError("unknown function '%s'" % self.name, self.pos, self.name_end)
        lo, hi, fn = spec[0], spec[1], spec[2]
        cdef int n = len(self.args)
        if n < lo or (hi >= 0 and n > hi):
            raise QuantaError("%s takes %s" % (self.name, arity_text(lo, hi)), self.pos, self.end)
        values = [(<Node>a).ev(env) for a in self.args]
        try:
            return norm(fn(self, *values))
        except QuantaError:
            raise
        except qnum.Interrupted:
            raise
        except ZeroDivisionError:
            raise QuantaError("division by zero", self.pos, self.end)
        except OverflowError:
            raise QuantaError("the result is too large for a float", self.pos, self.end)
        except (ValueError, TypeError) as e:
            raise QuantaError("%s: %s" % (self.name, e), self.pos, self.end)

    cpdef bint mentions(self, frozenset names, Env env):
        for a in self.args:
            if (<Node>a).mentions(names, env):
                return True
        user = env.funcs.get(self.name)
        if user is not None and env.depth < MAX_DEPTH:
            env.depth += 1
            try:
                return (<Node>user.body).mentions(names - frozenset(user.params), env)
            finally:
                env.depth -= 1
        return False

    cdef FNode fc(self, Env env, dict bind):
        if not self.mentions(frozenset(bind), env):
            return fconst(self, env)
        user = env.funcs.get(self.name)
        if user is not None:
            if len(self.args) != len(user.params):
                raise QuantaError("%s takes %d arguments" % (self.name, len(user.params)), self.pos, self.end)
            if env.depth >= 40:
                raise QuantaError("recursive functions can't be plotted", self.pos, self.end)
            inner = dict(bind)
            for p, a in zip(user.params, self.args):
                inner[p] = (<Node>a).fc(env, bind)
            env.depth += 1
            try:
                return (<Node>user.body).fc(env, inner)
            finally:
                env.depth -= 1
        args = [(<Node>a).fc(env, bind) for a in self.args]
        if len(args) == 1 and self.name in FLOAT1:
            return FCall1(FLOAT1[self.name], args[0])
        if len(args) == 2 and self.name in FLOAT2:
            return FCall2(FLOAT2[self.name], args[0], args[1])
        raise QuantaError("%s can't be used on a variable in a plot or integral" % self.name, self.pos, self.name_end)


cdef object call_user(Call node, object user, Env env):
    params = user.params
    if len(node.args) != len(params):
        raise QuantaError("%s takes %d argument%s" % (node.name, len(params), "" if len(params) == 1 else "s"),
                          node.pos, node.end)
    if env.depth >= MAX_DEPTH:
        raise QuantaError("too many nested calls (recursion deeper than %d)" % MAX_DEPTH, node.pos, node.end)
    values = [(<Node>a).ev(env) for a in node.args]
    saved = {p: env.vars.get(p) for p in params}
    for p, v in zip(params, values):
        env.vars[p] = v
    env.depth += 1
    try:
        return (<Node>user.body).ev(env)
    except QuantaError as e:
        # The error's position is inside the function's own source: point at the call.
        if e.pos >= 0 and getattr(e, "inner", None) is None:
            e.inner = "in %s(%s) = %s" % (node.name, ", ".join(params), user.source)
            e.pos, e.end = node.pos, node.end
        raise
    finally:
        env.depth -= 1
        for p, v in saved.items():
            if v is None:
                env.vars.pop(p, None)
            else:
                env.vars[p] = v


def arity_text(lo, hi):
    if lo == hi:
        return "%d argument%s" % (lo, "" if lo == 1 else "s")
    if hi < 0:
        return "at least %d argument%s" % (lo, "" if lo == 1 else "s")
    return "%d to %d arguments" % (lo, hi)


# ---------------------------------------------------------------------------------------
# Parser
# ---------------------------------------------------------------------------------------

cdef class Parser:
    cdef list toks
    cdef int i
    cdef Env env

    def __init__(self, list toks, Env env):
        self.toks = toks
        self.i = 0
        self.env = env

    cdef tuple peek(self):
        return self.toks[self.i]

    cdef tuple take(self):
        t = self.toks[self.i]
        if t[0] != "end":
            self.i += 1
        return t

    cdef bint at_op(self, str op):
        t = self.toks[self.i]
        return t[0] == "op" and t[1] == op

    cdef tuple expect(self, str op, str what):
        t = self.peek()
        if t[0] == "op" and t[1] == op:
            return self.take()
        raise QuantaError("expected %s" % what, t[2], max(t[3], t[2] + 1))

    cdef Node expression(self):
        return self.additive()

    cdef Node additive(self):
        cdef Node left = self.term()
        while self.at_op("+") or self.at_op("-"):
            op = self.take()[1]
            right = self.term()
            left = Bin(op, left, right, left.pos, right.end)
        return left

    cdef bint starts_value(self):
        # A name or "(" right after a value multiplies: 2pi, 3(x + 1). A number does not:
        # "3 4" is more likely a typo than 12.
        t = self.peek()
        return t[0] == "name" or (t[0] == "op" and t[1] == "(")

    cdef Node term(self):
        cdef Node left = self.unary()
        cdef Node right
        while True:
            t = self.peek()
            if t[0] == "op" and t[1] in ("*", "/", "//", "%"):
                self.take()
                right = self.unary()
                left = Bin(t[1], left, right, left.pos, right.end)
            elif self.starts_value():
                # Implicit multiplication: 2pi, 3(x + 1), 2x^2.
                right = self.power()
                left = Bin("*", left, right, left.pos, right.end)
            else:
                return left

    cdef Node unary(self):
        t = self.peek()
        if t[0] == "op" and t[1] in ("-", "+"):
            self.take()
            operand = self.unary()
            return Neg(operand, t[2], operand.end) if t[1] == "-" else operand
        return self.power()

    cdef Node power(self):
        cdef Node base = self.postfix()
        if self.at_op("^"):
            self.take()
            exponent = self.unary()     # right-associative; 2^-1 works
            return Bin("^", base, exponent, base.pos, exponent.end)
        return base

    cdef Node postfix(self):
        cdef Node node = self.primary()
        while self.at_op("!"):
            t = self.take()
            node = Fact(node, node.pos, t[3])
        return node

    cdef bint is_function(self, str name):
        return name in BUILTINS or name in SPECIAL or name in self.env.funcs

    cdef Node primary(self):
        t = self.take()
        kind, text, start, end = t
        if kind == "num":
            return Num(parse_number(text, start, end), start, end)
        if kind == "name":
            if self.is_function(text) and self.at_op("("):
                self.take()
                args = []
                if not self.at_op(")"):
                    args.append(self.expression())
                    while self.at_op(","):
                        self.take()
                        args.append(self.expression())
                close = self.expect(")", "')' to close %s(" % text)
                return Call(text, args, start, close[3], end)
            return Var(text, start, end)
        if kind == "op" and text == "(":
            inner = self.expression()
            close = self.expect(")", "')'")
            # Keep the parenthesis in the span, for error carets.
            inner.pos, inner.end = start, close[3]
            return inner
        if kind == "end":
            raise QuantaError("expected a value", start, start + 1)
        raise QuantaError("unexpected '%s'" % text, start, end)


def parse(str src, Env env):
    """
    One line of input: ("expr", node), ("assign", name, node) or
    ("define", name, params, node, body_source).
    """
    toks = lex(src)
    kinds = [t[0] for t in toks]
    texts = [t[1] for t in toks]
    # name(a, b) = body
    if len(toks) > 4 and kinds[0] == "name" and texts[1] == "(" and kinds[1] == "op":
        j = 2
        params = []
        while kinds[j] == "name":
            params.append(texts[j])
            j += 1
            if texts[j] == "," and kinds[j] == "op":
                j += 1
            else:
                break
        if texts[j] == ")" and kinds[j] == "op" and texts[j + 1] == "=" and kinds[j + 1] == "op":
            name = texts[0]
            check_assignable(name, toks[0], env, function=True)
            if len(set(params)) != len(params):
                raise QuantaError("parameter names must differ", toks[2][2], toks[j][3])
            body_start = toks[j + 2][2]
            p = Parser(toks[j + 2:], env)
            # The function may call itself: let the parser see it already.
            had = env.funcs.get(name)
            env.funcs[name] = UserFunc(tuple(params), None, "")
            try:
                body = p.expression()
                finish(p)
            finally:
                if had is None:
                    del env.funcs[name]
                else:
                    env.funcs[name] = had
            return ("define", name, tuple(params), body, src[body_start:].strip())
    if len(toks) > 2 and kinds[0] == "name" and texts[1] == "=" and kinds[1] == "op":
        check_assignable(texts[0], toks[0], env, function=False)
        p = Parser(toks[2:], env)
        node = p.expression()
        finish(p)
        return ("assign", texts[0], node)
    p = Parser(toks, env)
    node = p.expression()
    finish(p)
    return ("expr", node)


cdef void finish(Parser p) except *:
    t = p.peek()
    if t[0] != "end":
        if t[0] == "op" and t[1] == ")":
            raise QuantaError("unmatched ')'", t[2], t[3])
        if t[0] == "op" and t[1] == "=":
            raise QuantaError("'=' assigns only to a name, like x = 2 or f(x) = x^2", t[2], t[3])
        raise QuantaError("unexpected '%s'" % t[1], t[2], t[3])


cdef void check_assignable(str name, tuple tok, Env env, bint function) except *:
    if name in CONSTANTS:
        raise QuantaError("%s is a constant" % name, tok[2], tok[3])
    if name in BUILTINS or name in SPECIAL:
        raise QuantaError("%s is a built-in function" % name, tok[2], tok[3])
    if name == "ans":
        raise QuantaError("ans holds the last result", tok[2], tok[3])
    if function and name in env.vars:
        raise QuantaError("%s is a variable (:del %s first)" % (name, name), tok[2], tok[3])
    if not function and name in env.funcs:
        raise QuantaError("%s is a function (:del %s first)" % (name, name), tok[2], tok[3])


# ---------------------------------------------------------------------------------------
# Float compilation
# ---------------------------------------------------------------------------------------

ctypedef double (*f1_t)(double) noexcept nogil
ctypedef double (*f2_t)(double, double) noexcept nogil


cdef class FNode:
    cdef double fv(self, double x) noexcept nogil:
        return NAN


cdef class FConst(FNode):
    cdef double v

    def __init__(self, double v):
        self.v = v

    cdef double fv(self, double x) noexcept nogil:
        return self.v


cdef class FVar(FNode):
    cdef double fv(self, double x) noexcept nogil:
        return x


cdef class FNeg(FNode):
    cdef FNode a

    def __init__(self, FNode a):
        self.a = a

    cdef double fv(self, double x) noexcept nogil:
        return -self.a.fv(x)


cdef class FBin(FNode):
    cdef int op
    cdef FNode a, b

    def __init__(self, int op, FNode a, FNode b):
        self.op = op
        self.a = a
        self.b = b

    cdef double fv(self, double x) noexcept nogil:
        cdef double l = self.a.fv(x), r = self.b.fv(x)
        if self.op == 0:
            return l + r
        if self.op == 1:
            return l - r
        if self.op == 2:
            return l * r
        if self.op == 3:
            return l / r
        if self.op == 4:
            return c_pow(l, r)
        if self.op == 5:
            return l - r * floor(l / r)
        return floor(l / r)


cdef class FCall1(FNode):
    cdef f1_t fn
    cdef FNode a

    def __init__(self, size_t fn, FNode a):
        self.fn = <f1_t>fn
        self.a = a

    cdef double fv(self, double x) noexcept nogil:
        return self.fn(self.a.fv(x))


cdef class FCall2(FNode):
    cdef f2_t fn
    cdef FNode a, b

    def __init__(self, size_t fn, FNode a, FNode b):
        self.fn = <f2_t>fn
        self.a = a
        self.b = b

    cdef double fv(self, double x) noexcept nogil:
        return self.fn(self.a.fv(x), self.b.fv(x))


cdef double c_fact(double x) noexcept nogil:
    return tgamma(x + 1)

cdef double c_ln(double x) noexcept nogil:
    return log(x) if x >= 0 else NAN

cdef double c_sign(double x) noexcept nogil:
    return (x > 0) - (x < 0)

cdef double c_deg(double x) noexcept nogil:
    return x * 180.0 / M_PI

cdef double c_rad(double x) noexcept nogil:
    return x * M_PI / 180.0

cdef double c_logb(double x, double b) noexcept nogil:
    return log(x) / log(b)

cdef double c_nroot(double x, double n) noexcept nogil:
    if x < 0 and fmod_int_odd(n):
        return -c_pow(-x, 1.0 / n)
    return c_pow(x, 1.0 / n)

cdef bint fmod_int_odd(double n) noexcept nogil:
    return n == floor(n) and (<long long>n) % 2 != 0


FLOAT1 = {
    "sin": <size_t>sin, "cos": <size_t>cos, "tan": <size_t>tan, "asin": <size_t>asin,
    "acos": <size_t>acos, "atan": <size_t>atan, "sinh": <size_t>sinh, "cosh": <size_t>cosh,
    "tanh": <size_t>tanh, "asinh": <size_t>asinh, "acosh": <size_t>acosh, "atanh": <size_t>atanh,
    "exp": <size_t>exp, "ln": <size_t>c_ln, "log": <size_t>c_ln, "log2": <size_t>log2,
    "log10": <size_t>log10, "sqrt": <size_t>sqrt, "cbrt": <size_t>cbrt, "abs": <size_t>fabs,
    "floor": <size_t>floor, "ceil": <size_t>ceil, "round": <size_t>c_round, "gamma": <size_t>tgamma,
    "erf": <size_t>erf, "sign": <size_t>c_sign, "deg": <size_t>c_deg, "rad": <size_t>c_rad,
}
FLOAT2 = {
    "atan2": <size_t>atan2, "hypot": <size_t>hypot, "log": <size_t>c_logb, "nroot": <size_t>c_nroot,
    "min": <size_t>fmin, "max": <size_t>fmax,
}


cdef FNode fconst(Node node, Env env):
    v = node.ev(env)
    if type(v) is complex:
        raise QuantaError("complex values can't be used here", node.pos, node.end)
    if type(v) is str:
        raise QuantaError("text can't be used here", node.pos, node.end)
    return FConst(float(v))


def value_at(FNode f, double x):
    return f.fv(x)


cpdef FNode compile_float(Node node, Env env, str var="x"):
    """node as a function of the variable var, for plots and numerical methods."""
    return node.fc(env, {var: FVar()})


# ---------------------------------------------------------------------------------------
# Numerical methods on compiled trees
# ---------------------------------------------------------------------------------------

# Gauss-Kronrod 7-15 nodes and weights (QUADPACK).
cdef double[8] XGK = [0.991455371120812639206854697526329, 0.949107912342758524526189684047851,
                      0.864864423359769072789712788640926, 0.741531185599394439863864773280788,
                      0.586087235467691130294144845693013, 0.405845151377397166906606412076961,
                      0.207784955007898467600689403773245, 0.0]
cdef double[8] WGK = [0.022935322010529224963732008058970, 0.063092092629978553290700663189204,
                      0.104790010322250183839876322541518, 0.140653259715525918745189590510238,
                      0.169004726639267902826583426598550, 0.190350578064785409913256402421014,
                      0.204432940075298892414161999234649, 0.209482141084727828012999174891714]
cdef double[4] WG = [0.129484966168869693270611432679082, 0.279705391489276667901467771423780,
                     0.381830050505118944950369775488975, 0.417959183673469387755102040816327]


cdef class Integrand:
    """f on [a, b], with infinite bounds mapped onto a finite interval."""
    cdef FNode f
    cdef int mode           # 0 finite, 1 [a, inf), 2 (-inf, b], 3 (-inf, inf)
    cdef double a, b
    cdef long evals

    def __init__(self, FNode f, int mode, double a, double b):
        self.f = f
        self.mode = mode
        self.a = a
        self.b = b
        self.evals = 0

    cdef double at(self, double t) noexcept nogil:
        cdef double u
        self.evals += 1
        if self.mode == 0:
            return self.f.fv(t)
        if self.mode == 1:
            return self.f.fv(self.a + t / (1 - t)) / ((1 - t) * (1 - t))
        if self.mode == 2:
            return self.f.fv(self.b - (1 - t) / t) / (t * t)
        u = 1 - t * t
        return self.f.fv(t / u) * (1 + t * t) / (u * u)


cdef void gk15(Integrand g, double a, double b, double *result, double *error) noexcept nogil:
    cdef double c = 0.5 * (a + b), h = 0.5 * (b - a), fc = g.at(c)
    cdef double k = fc * WGK[7], gs = fc * WG[3], dx, f1, f2
    cdef int j
    for j in range(7):
        dx = h * XGK[j]
        f1 = g.at(c - dx)
        f2 = g.at(c + dx)
        k += WGK[j] * (f1 + f2)
        if j % 2 == 1:
            gs += WG[j // 2] * (f1 + f2)
    result[0] = k * h
    error[0] = fabs((k - gs) * h)


cdef double adapt(Integrand g, double a, double b, double tol, int depth, double *err) noexcept nogil:
    cdef double r, e, m, e1 = 0, e2 = 0, r1
    gk15(g, a, b, &r, &e)
    if e <= tol or depth >= 48 or g.evals > 2000000 or not isfinite(r):
        err[0] += e
        return r
    m = 0.5 * (a + b)
    r1 = adapt(g, a, m, tol * 0.5, depth + 1, &e1)
    r1 += adapt(g, m, b, tol * 0.5, depth + 1, &e2)
    err[0] += e1 + e2
    return r1


def integrate(FNode f, double a, double b):
    """(value, error estimate, evaluations) of the integral of f from a to b."""
    cdef double sign = 1, err = 0, r, lo, hi
    if a == b:
        return 0.0, 0.0, 0
    if a > b:
        a, b = b, a
        sign = -1
    cdef int mode = (2 if a == -INFINITY else 0) + (1 if b == INFINITY else 0)
    cdef Integrand g = Integrand(f, mode, a, b)
    lo, hi = (a, b) if mode == 0 else (0.0, 1.0) if mode in (1, 2) else (-1.0, 1.0)
    with nogil:
        r = adapt(g, lo, hi, 1e-11 * (1 + fabs(hi - lo)), 0, &err)
    if not isfinite(r):
        raise ValueError("the integrand is not finite on this interval")
    return sign * r, err, g.evals


def find_root(FNode f, double a, double b):
    """A root of f in [a, b] by Brent's method, after a scan for a sign change if needed."""
    cdef double fa = f.fv(a), fb = f.fv(b), x, fx, step
    cdef int i
    if fa == 0:
        return a
    if fb == 0:
        return b
    if not (fa * fb < 0):
        step = (b - a) / 2000
        x = a
        fa = f.fv(a)
        for i in range(2000):
            fx = f.fv(x + step)
            if fx == 0:
                return x + step
            if isfinite(fa) and isfinite(fx) and fa * fx < 0:
                a, b = x, x + step
                break
            x += step
            fa = fx
        else:
            raise ValueError("no sign change found between %g and %g" % (a, b))
        fa = f.fv(a)
        fb = f.fv(b)
    cdef double c = a, fc = fa, d = b - a, e = d, tol, m, p, q, r, s
    for i in range(200):
        if (fb > 0) == (fc > 0):
            c = a
            fc = fa
            d = b - a
            e = d
        if fabs(fc) < fabs(fb):
            a, b, c = b, c, b
            fa, fb, fc = fb, fc, fb
        tol = 2e-16 * fabs(b) + 1e-300
        m = 0.5 * (c - b)
        if fabs(m) <= tol or fb == 0:
            return b
        if fabs(e) >= tol and fabs(fa) > fabs(fb):
            s = fb / fa
            if a == c:
                p = 2 * m * s
                q = 1 - s
            else:
                q = fa / fc
                r = fb / fc
                p = s * (2 * m * q * (q - r) - (b - a) * (r - 1))
                q = (q - 1) * (r - 1) * (s - 1)
            if p > 0:
                q = -q
            else:
                p = -p
            if 2 * p < min(3 * m * q - fabs(tol * q), fabs(e * q)):
                e = d
                d = p / q
            else:
                d = m
                e = m
        else:
            d = m
            e = m
        a = b
        fa = fb
        b += d if fabs(d) > tol else (tol if m > 0 else -tol)
        fb = f.fv(b)
    return b


def derivative(FNode f, double x):
    """f'(x) by Ridders' extrapolation of central differences: (value, error estimate)."""
    cdef double h = 0.1 * max(1.0, fabs(x)), err = 1e300, ans = NAN, errt, fac
    cdef double a[10][10]
    cdef int i, j
    a[0][0] = (f.fv(x + h) - f.fv(x - h)) / (2 * h)
    for i in range(1, 10):
        h /= 1.4
        a[0][i] = (f.fv(x + h) - f.fv(x - h)) / (2 * h)
        fac = 1.96
        for j in range(1, i + 1):
            a[j][i] = (a[j - 1][i] * fac - a[j - 1][i - 1]) / (fac - 1)
            fac *= 1.96
            errt = max(fabs(a[j][i] - a[j - 1][i]), fabs(a[j][i] - a[j - 1][i - 1]))
            if errt <= err:
                err = errt
                ans = a[j][i]
        if fabs(a[i][i] - a[i - 1][i - 1]) >= 2 * err:
            break
    return ans, err


# ---------------------------------------------------------------------------------------
# Built-in functions
# ---------------------------------------------------------------------------------------

def real_float(Node node, v):
    v = as_real(v, node)
    return float(v)


def fn_float1(name, real_fn, complex_fn=None):
    def apply(node, v):
        if type(v) is complex:
            if complex_fn is None:
                raise QuantaError("%s needs a real number" % name, node.pos, node.end)
            return complex_fn(v)
        v = as_real(v, node)
        try:
            return real_fn(float(v))
        except ValueError:
            if complex_fn is not None:
                return complex_fn(complex(v))
            raise QuantaError("%s(%s) is undefined" % (name, describe_short(v)), node.pos, node.end)
    return apply


def fn_sqrt(node, v):
    if is_exact(v):
        r = exact_root(v, 2)
        if r is not None:
            return r
        if v < 0:
            r = exact_root(-v, 2)
            if r is not None:
                return complex(0, float(r))
    if type(v) is complex or as_real(v, node) < 0:
        return cmath.sqrt(v)
    return math.sqrt(v)


def fn_nroot(node, v, n):
    n = as_int(n, node, "root index")
    if n < 1:
        raise QuantaError("the root index must be at least 1", node.pos, node.end)
    if is_exact(v):
        r = exact_root(v, n)
        if r is not None:
            return r
    v = as_real(v, node)
    if v < 0 and n % 2 == 1:
        return -(float(-v) ** (1.0 / n))
    if v < 0:
        return complex(v) ** (1.0 / n)
    return float(v) ** (1.0 / n)


def fn_log(node, v, base=None):
    if base is None:
        if type(v) is complex or (type(v) is not str and v < 0):
            return cmath.log(v)
        if v == 0:
            raise QuantaError("log(0) is -∞", node.pos, node.end)
        if type(v) is int:
            return math.log(v)        # exact for huge integers too
        return math.log(float(v))
    if is_exact(v) and type(base) is int and base > 1 and v > 0:
        # Exact when v is a power of the base: log(1024, 2) = 10.
        k = round(math.log(v) / math.log(base))
        if k >= 0 and base ** k == v:
            return k
        if k < 0 and Fraction(1, base ** -k) == v:
            return k
    return math.log(real_float(node, v)) / math.log(real_float(node, base))


def fn_round(node, v, digits=0):
    digits = as_int(digits, node, "digit count")
    v = as_real(v, node)
    r = round(Fraction(v) if is_exact(v) else v, digits)
    return r if digits else int(r)


def fn_gcd(node, *values):
    values = [as_real(v, node) for v in values]
    if all(type(v) is int for v in values):
        return math.gcd(*values)
    fr = [Fraction(v) for v in values if is_exact(v)]
    if len(fr) != len(values):
        raise QuantaError("gcd needs exact numbers", node.pos, node.end)
    # gcd of fractions: gcd of numerators over lcm of denominators.
    return Fraction(math.gcd(*[f.numerator for f in fr]), math.lcm(*[f.denominator for f in fr]))


def fn_lcm(node, *values):
    values = [as_int(v, node) for v in values]
    return math.lcm(*values)


def fn_isprime(node, v):
    return 1 if qnum.is_prime(as_int(v, node)) else 0


def fn_factor(node, v):
    n = as_int(v, node)
    sign, factors, rest, _ = qnum.factorize(n)
    return format_factors(sign, factors, rest)


def format_factors(sign, factors, rest):
    sup = str.maketrans("0123456789", "⁰¹²³⁴⁵⁶⁷⁸⁹")
    parts = [str(p) + (str(e).translate(sup) if e > 1 else "") for p, e in factors.items()]
    if rest != 1:
        parts.append("(%d)" % rest)
    text = " · ".join(parts) or "1"
    return ("-" if sign < 0 else "") + text


def fn_divfun(index):
    def apply(node, v):
        n = as_int(v, node)
        if n < 1:
            raise QuantaError("needs a positive integer", node.pos, node.end)
        return qnum.divisor_functions(n)[index]
    return apply


def fn_fib(node, v):
    n = as_int(v, node)
    if abs(n) > 5_000_000:
        raise QuantaError("fib stops at n = 5 000 000 here", node.pos, node.end)
    neg = n < 0
    n = abs(n)
    a, b = 0, 1            # F(k), F(k+1), by doubling: F(2k) = F(k)(2F(k+1) - F(k))
    for bit in bin(n)[2:]:
        a, b = a * (2 * b - a), a * a + b * b
        if bit == "1":
            a, b = b, a + b
    return -a if neg and n % 2 == 0 else a


def fn_catalan(node, v):
    n = as_int(v, node)
    if n < 0 or n > 200_000:
        raise QuantaError("catalan needs 0 <= n <= 200000", node.pos, node.end)
    return math.comb(2 * n, n) // (n + 1)


def fn_modpow(node, a, b, m):
    a, b, m = as_int(a, node), as_int(b, node), as_int(m, node)
    if m == 0:
        raise QuantaError("the modulus can't be 0", node.pos, node.end)
    return pow(a, b, m)


def fn_modinv(node, a, m):
    a, m = as_int(a, node), as_int(m, node)
    try:
        return pow(a, -1, m)
    except ValueError:
        raise QuantaError("%d has no inverse modulo %d (gcd is %d)" % (a, m, math.gcd(a, m)), node.pos, node.end)


def fn_base(node, v, b):
    n = as_int(v, node)
    b = as_int(b, node, "base")
    if not 2 <= b <= 36:
        raise QuantaError("the base must be between 2 and 36", node.pos, node.end)
    if n.bit_length() > 200_000:
        raise QuantaError("too large to write out", node.pos, node.end)
    digits = "0123456789abcdefghijklmnopqrstuvwxyz"
    sign = "-" if n < 0 else ""
    n = abs(n)
    out = []
    while True:
        n, r = divmod(n, b)
        out.append(digits[r])
        if not n:
            break
    prefix = {2: "0b", 8: "0o", 16: "0x"}.get(b, "")
    return sign + prefix + "".join(reversed(out)) + ("" if prefix or b == 10 else " (base %d)" % b)


def fn_frac(node, v, maxden=10_000):
    v = as_real(v, node)
    maxden = as_int(maxden, node, "largest denominator")
    if maxden < 1:
        raise QuantaError("the largest denominator must be at least 1", node.pos, node.end)
    if type(v) is float and not math.isfinite(v):
        raise QuantaError("not a finite number", node.pos, node.end)
    return Fraction(v).limit_denominator(maxden)


def fn_cf(node, v, int terms=24):
    """Continued fraction [a0; a1, a2, …]."""
    v = as_real(v, node)
    x = Fraction(v) if is_exact(v) else Fraction(float(v))
    out = []
    while len(out) < terms:
        a = math.floor(x)
        out.append(a)
        x -= a
        if x == 0:
            break
        x = 1 / x
    exact = x == 0 or len(out) < terms
    text = "[%d" % out[0] + ("; " + ", ".join(map(str, out[1:])) if len(out) > 1 else "") + ("]" if exact else ", …]")
    return text


def fn_stats(name):
    def apply(node, *values):
        values = [as_real(v, node) for v in values]
        n = len(values)
        if name == "sum":
            return sum(values, 0)
        if name == "prod":
            r = 1
            for v in values:
                r = arith("*", r, v, node)
            return r
        if name == "mean":
            return arith("/", sum(values, 0), n, node)
        if name == "median":
            s = sorted(values)
            return s[n // 2] if n % 2 else arith("/", s[n // 2 - 1] + s[n // 2], 2, node)
        if name in ("var", "stdev"):
            if n < 2:
                raise QuantaError("%s needs at least 2 values" % name, node.pos, node.end)
            mean = arith("/", sum(values, 0), n, node)
            ss = sum([(v - mean) ** 2 for v in values], 0)
            var = arith("/", ss, n - 1, node)      # sample variance, exact for exact data
            return var if name == "var" else fn_sqrt(node, var)
        if name == "min":
            return min(values)
        return max(values)
    return apply


def fn_num(node, v):
    v = as_real(v, node)
    return Fraction(v).numerator


def fn_den(node, v):
    v = as_real(v, node)
    return Fraction(v).denominator


def fn_abs(node, v):
    if type(v) is str:
        raise QuantaError("text has no absolute value", node.pos, node.end)
    return abs(v)


def fn_sign(node, v):
    v = as_real(v, node)
    return (v > 0) - (v < 0)


def fn_floor(node, v):
    return math.floor(as_real(v, node))


def fn_ceil(node, v):
    return math.ceil(as_real(v, node))


def fn_real(node, v):
    return v.real if type(v) is complex else as_real(v, node)


def fn_imag(node, v):
    return v.imag if type(v) is complex else 0


def fn_conj(node, v):
    return v.conjugate() if type(v) is complex else as_real(v, node)


def fn_arg(node, v):
    return cmath.phase(complex(v))


def fn_to_float(node, v):
    return complex(v) if type(v) is complex else float(as_real(v, node))


def fn_digitsum(node, v, b=10):
    n = abs(as_int(v, node))
    b = as_int(b, node, "base")
    if b < 2:
        raise QuantaError("the base must be at least 2", node.pos, node.end)
    if b == 10 and n.bit_length() < 200_000:
        return sum(map(int, str(n)))
    s = 0
    while n:
        n, r = divmod(n, b)
        s += r
    return s


def fn_ndigits(node, v):
    n = abs(as_int(v, node))
    return digit_count(n)


def digit_count(n):
    if n == 0:
        return 1
    k = int(n.bit_length() * 0.30102999566398120) - 1
    k = max(k, 0)
    while 10 ** (k + 1) <= n:
        k += 1
    return k + 1


def fn_binom(node, n, k):
    n, k = as_int(n, node), as_int(k, node)
    if k < 0 or k > n >= 0:
        return 0
    if n < 0:
        # Generalized binomial: C(-n, k) = (-1)^k C(n + k - 1, k).
        return (-1) ** k * math.comb(-n + k - 1, k)
    if min(k, n - k) > 200_000:
        raise QuantaError("too large", node.pos, node.end)
    return math.comb(n, k)


def fn_perm(node, n, k):
    n, k = as_int(n, node), as_int(k, node)
    if k > 200_000:
        raise QuantaError("too large", node.pos, node.end)
    return math.perm(n, k)


def fn_nextprime(node, v):
    return qnum.next_prime(as_int(v, node))


def fn_prevprime(node, v):
    return qnum.prev_prime(as_int(v, node))


def fn_pi(node, v):
    return qnum.prime_count(as_int(v, node))


def fn_gamma(node, v):
    v = as_real(v, node)
    if type(v) is int and v > 0:
        if v > MAX_FACTORIAL:
            raise QuantaError("too large", node.pos, node.end)
        return math.factorial(v - 1)
    return math.gamma(float(v))


def fn_hypot(node, *values):
    return math.hypot(*[real_float(node, v) for v in values])


def fn_atan2(node, y, x):
    return math.atan2(real_float(node, y), real_float(node, x))


def fn_deg(node, v):
    v = as_real(v, node)
    return v * 180 / math.pi


def fn_rad(node, v):
    v = as_real(v, node)
    return v * math.pi / 180


def fn_cbrt(node, v):
    return fn_nroot(node, v, 3)


def fn_exp(node, v):
    if type(v) is complex:
        return cmath.exp(v)
    v = as_real(v, node)
    if v == 0:
        return 1
    return math.exp(float(v))


# name: (min args, max args (-1 = any), implementation, signature, help)
BUILTINS = {
    "sqrt": (1, 1, fn_sqrt, "sqrt(x)", "square root, exact for perfect squares: sqrt(8/18) = 2/3"),
    "cbrt": (1, 1, fn_cbrt, "cbrt(x)", "cube root, exact when possible"),
    "nroot": (2, 2, fn_nroot, "nroot(x, n)", "n-th root, exact when possible"),
    "abs": (1, 1, fn_abs, "abs(x)", "absolute value (modulus for complex numbers)"),
    "sign": (1, 1, fn_sign, "sign(x)", "-1, 0 or 1"),
    "floor": (1, 1, fn_floor, "floor(x)", "largest integer <= x"),
    "ceil": (1, 1, fn_ceil, "ceil(x)", "smallest integer >= x"),
    "round": (1, 2, fn_round, "round(x, digits)", "round half to even, exact for fractions"),
    "num": (1, 1, fn_num, "num(x)", "numerator"),
    "den": (1, 1, fn_den, "den(x)", "denominator"),
    "float": (1, 1, fn_to_float, "float(x)", "x as a floating-point number"),
    "frac": (1, 2, fn_frac, "frac(x, maxden)", "best fraction with a denominator up to maxden: frac(0.142857) = 1/7"),
    "cf": (1, 2, fn_cf, "cf(x, terms)", "continued fraction: cf(415/93) = [4; 2, 6, 7]"),
    "exp": (1, 1, fn_exp, "exp(x)", "e^x"),
    "ln": (1, 1, fn_log, "ln(x)", "natural logarithm"),
    "log": (1, 2, fn_log, "log(x, base)", "logarithm, natural without a base; exact for powers: log(1024, 2) = 10"),
    "log2": (1, 1, lambda node, v: fn_log(node, v, 2), "log2(x)", "base-2 logarithm"),
    "log10": (1, 1, lambda node, v: fn_log(node, v, 10), "log10(x)", "base-10 logarithm"),
    "sin": (1, 1, fn_float1("sin", math.sin, cmath.sin), "sin(x)", "sine, x in radians"),
    "cos": (1, 1, fn_float1("cos", math.cos, cmath.cos), "cos(x)", "cosine"),
    "tan": (1, 1, fn_float1("tan", math.tan, cmath.tan), "tan(x)", "tangent"),
    "asin": (1, 1, fn_float1("asin", math.asin, cmath.asin), "asin(x)", "arcsine"),
    "acos": (1, 1, fn_float1("acos", math.acos, cmath.acos), "acos(x)", "arccosine"),
    "atan": (1, 1, fn_float1("atan", math.atan, cmath.atan), "atan(x)", "arctangent"),
    "atan2": (2, 2, fn_atan2, "atan2(y, x)", "angle of the point (x, y)"),
    "sinh": (1, 1, fn_float1("sinh", math.sinh, cmath.sinh), "sinh(x)", "hyperbolic sine"),
    "cosh": (1, 1, fn_float1("cosh", math.cosh, cmath.cosh), "cosh(x)", "hyperbolic cosine"),
    "tanh": (1, 1, fn_float1("tanh", math.tanh, cmath.tanh), "tanh(x)", "hyperbolic tangent"),
    "asinh": (1, 1, fn_float1("asinh", math.asinh, cmath.asinh), "asinh(x)", "inverse hyperbolic sine"),
    "acosh": (1, 1, fn_float1("acosh", math.acosh, cmath.acosh), "acosh(x)", "inverse hyperbolic cosine"),
    "atanh": (1, 1, fn_float1("atanh", math.atanh, cmath.atanh), "atanh(x)", "inverse hyperbolic tangent"),
    "deg": (1, 1, fn_deg, "deg(x)", "radians to degrees"),
    "rad": (1, 1, fn_rad, "rad(x)", "degrees to radians"),
    "hypot": (1, -1, fn_hypot, "hypot(x, y, …)", "Euclidean length"),
    "gamma": (1, 1, fn_gamma, "gamma(x)", "Γ(x); exact (n-1)! for positive integers"),
    "erf": (1, 1, fn_float1("erf", math.erf), "erf(x)", "error function"),
    "real": (1, 1, fn_real, "real(z)", "real part"),
    "imag": (1, 1, fn_imag, "imag(z)", "imaginary part"),
    "conj": (1, 1, fn_conj, "conj(z)", "complex conjugate"),
    "arg": (1, 1, fn_arg, "arg(z)", "angle of a complex number"),
    "gcd": (1, -1, fn_gcd, "gcd(a, b, …)", "greatest common divisor, also of fractions"),
    "lcm": (1, -1, fn_lcm, "lcm(a, b, …)", "least common multiple"),
    "isprime": (1, 1, fn_isprime, "isprime(n)", "1 when n is prime (exact below 3.3e24, BPSW above)"),
    "factor": (1, 1, fn_factor, "factor(n)", "prime factorization: trial division, then Pollard-Brent"),
    "nextprime": (1, 1, fn_nextprime, "nextprime(n)", "smallest prime > n"),
    "prevprime": (1, 1, fn_prevprime, "prevprime(n)", "largest prime < n"),
    "primepi": (1, 1, fn_pi, "primepi(n)", "number of primes <= n (segmented sieve, n <= 10^11)"),
    "phi": (1, 1, fn_divfun(0), "phi(n)", "Euler's totient"),
    "sigma": (1, 1, fn_divfun(1), "sigma(n)", "sum of divisors"),
    "tau": (1, 1, fn_divfun(2), "tau(n)", "number of divisors"),
    "mobius": (1, 1, fn_divfun(3), "mobius(n)", "Möbius function μ(n)"),
    "modpow": (3, 3, fn_modpow, "modpow(a, b, m)", "a^b mod m, fast for huge b"),
    "modinv": (2, 2, fn_modinv, "modinv(a, m)", "inverse of a modulo m"),
    "binom": (2, 2, fn_binom, "binom(n, k)", "binomial coefficient"),
    "perm": (2, 2, fn_perm, "perm(n, k)", "k-permutations of n"),
    "fib": (1, 1, fn_fib, "fib(n)", "Fibonacci number by fast doubling: fib(10000) is instant"),
    "catalan": (1, 1, fn_catalan, "catalan(n)", "Catalan number"),
    "digitsum": (1, 2, fn_digitsum, "digitsum(n, base)", "sum of the digits"),
    "ndigits": (1, 1, fn_ndigits, "ndigits(n)", "number of decimal digits"),
    "base": (2, 2, fn_base, "base(n, b)", "n written in base b (2..36)"),
    "hex": (1, 1, lambda node, v: fn_base(node, v, 16), "hex(n)", "n in hexadecimal"),
    "bin": (1, 1, lambda node, v: fn_base(node, v, 2), "bin(n)", "n in binary"),
    "oct": (1, 1, lambda node, v: fn_base(node, v, 8), "oct(n)", "n in octal"),
    "min": (1, -1, fn_stats("min"), "min(a, b, …)", "smallest value"),
    "max": (1, -1, fn_stats("max"), "max(a, b, …)", "largest value"),
    "sum": (1, -1, fn_stats("sum"), "sum(a, b, …)", "sum of values"),
    "prod": (1, -1, fn_stats("prod"), "prod(a, b, …)", "product of values"),
    "mean": (1, -1, fn_stats("mean"), "mean(a, b, …)", "arithmetic mean, exact"),
    "median": (1, -1, fn_stats("median"), "median(a, b, …)", "median"),
    "var": (2, -1, fn_stats("var"), "var(a, b, …)", "sample variance, exact"),
    "stdev": (2, -1, fn_stats("stdev"), "stdev(a, b, …)", "sample standard deviation"),
}


# ---------------------------------------------------------------------------------------
# Special forms: their first argument is an expression in a variable, not a value
# ---------------------------------------------------------------------------------------

cdef double bound(Node node, Env env):
    v = node.ev(env)
    if type(v) is complex or type(v) is str:
        raise QuantaError("a bound must be a real number", node.pos, node.end)
    return float(v)


def sp_integrate(Call node, Env env):
    if len(node.args) != 3:
        raise QuantaError("integrate(f(x), a, b)", node.pos, node.end)
    f = compile_float(node.args[0], env, "x")
    a = bound(node.args[1], env)
    b = bound(node.args[2], env)
    try:
        value, err, evals = integrate(f, a, b)
    except ValueError as e:
        raise QuantaError(str(e), node.pos, node.end)
    env.vars["_error"] = err
    return value


def sp_solve(Call node, Env env):
    if len(node.args) != 3:
        raise QuantaError("solve(f(x), a, b) finds x in [a, b] where f(x) = 0", node.pos, node.end)
    f = compile_float(node.args[0], env, "x")
    a = bound(node.args[1], env)
    b = bound(node.args[2], env)
    if not a < b:
        raise QuantaError("solve needs a < b", node.pos, node.end)
    try:
        return find_root(f, a, b)
    except ValueError as e:
        raise QuantaError(str(e), node.pos, node.end)


def sp_deriv(Call node, Env env):
    if len(node.args) != 2:
        raise QuantaError("deriv(f(x), x0)", node.pos, node.end)
    f = compile_float(node.args[0], env, "x")
    value, err = derivative(f, bound(node.args[1], env))
    env.vars["_error"] = err
    return value


def sp_series(Call node, Env env, bint product=False):
    name = "product" if product else "series"
    if len(node.args) != 4 or not isinstance(node.args[1], Var):
        raise QuantaError("%s(f(k), k, a, b)" % name, node.pos, node.end)
    var = (<Var>node.args[1]).name
    a = as_int(node.args[2].ev(env), node.args[2], "bound")
    b = as_int(node.args[3].ev(env), node.args[3], "bound")
    if b - a > 1_000_000:
        raise QuantaError("%s is limited to a million terms" % name, node.pos, node.end)
    saved = env.vars.get(var)
    total = 1 if product else 0
    body = <Node>node.args[0]
    try:
        for k in range(a, b + 1):
            env.vars[var] = k
            total = arith("*" if product else "+", total, body.ev(env), node)
            if k % 1024 == 0:
                qnum.check_interrupt_py()
    finally:
        if saved is None:
            env.vars.pop(var, None)
        else:
            env.vars[var] = saved
    return total


SPECIAL = {
    "integrate": (3, 3, sp_integrate, "integrate(f(x), a, b)",
                  "definite integral (adaptive Gauss-Kronrod; a or b may be ±inf)"),
    "solve": (3, 3, sp_solve, "solve(f(x), a, b)", "a root of f in [a, b] (Brent's method)"),
    "deriv": (2, 2, sp_deriv, "deriv(f(x), x0)", "derivative at x0 (Ridders' extrapolation)"),
    "series": (4, 4, sp_series, "series(f(k), k, a, b)", "exact sum: series(1/k^2, k, 1, 20)"),
    "product": (4, 4, lambda node, env: sp_series(node, env, True), "product(f(k), k, a, b)", "exact product"),
}


# ---------------------------------------------------------------------------------------
# Showing values
# ---------------------------------------------------------------------------------------

INT_DIGITS_SHOWN = 20_000


def int_text(n):
    """n in decimal, or its first and last digits when it is very long."""
    if n.bit_length() <= INT_DIGITS_SHOWN * 3.32:
        return str(n)
    count = digit_count(abs(n))
    head = str(abs(n) // 10 ** (count - 30))
    tail = str(abs(n) % 10 ** 30).zfill(30)
    return "%s%s…%s" % ("-" if n < 0 else "", head, tail)


def int_sci(n, count):
    """n with 8 significant digits, from its leading digits only (no full conversion)."""
    lead = abs(n) // 10 ** (count - 9)      # 9 digits; the last one rounds
    lead = (lead + 5) // 10
    if lead >= 10 ** 8:
        lead //= 10
        count += 1
    digits = str(lead)
    return "%s%s.%se%d" % ("-" if n < 0 else "", digits[0], digits[1:].rstrip("0") or "0", count - 1)


def decimal_text(fr, int prec):
    """
    The decimal expansion of a fraction: (text, exact). Repeating digits are shown once in
    parentheses when the cycle starts within 120 digits: 1/7 = 0.(142857).
    """
    sign = "-" if fr < 0 else ""
    n = abs(fr.numerator)
    d = fr.denominator
    ip, r = divmod(n, d)
    if ip.bit_length() > 3000:
        return sci_text(fr, prec), False
    seen = {}
    out = []
    while r and len(out) < 120:
        if r in seen:
            k = seen[r]
            return "%s%d.%s(%s)" % (sign, ip, "".join(out[:k]), "".join(out[k:])), True
        seen[r] = len(out)
        q, r = divmod(r * 10, d)
        out.append(chr(48 + q))
    if r == 0:
        return sign + str(ip) + ("." + "".join(out) if out else ""), True
    return sci_text(fr, prec), False


def sci_text(fr, int prec):
    with localcontext() as ctx:
        ctx.prec = prec
        value = Decimal(fr.numerator) / Decimal(fr.denominator)
        if abs(value.adjusted()) < 16:
            text = format(value, "f")
            if "." in text:
                text = text.rstrip("0").rstrip(".")
            return text
        return format(value, "e")


def float_text(double v, int prec):
    if v != v:
        return "undefined (NaN)"
    if v == INFINITY:
        return "∞"
    if v == -INFINITY:
        return "-∞"
    # 15 digits: what a double holds reliably, so 0.1 + 0.2 style noise stays hidden.
    text = format(v, ".%dg" % min(prec, 15))
    return text.replace("e+", "e")


def describe_short(v):
    if type(v) is int:
        return int_text(v)
    if type(v) is Fraction:
        return "%s/%s" % (int_text(v.numerator), int_text(v.denominator))
    if type(v) is float:
        return float_text(v, 12)
    if type(v) is complex:
        return complex_text(v, 12)
    return str(v)


def complex_text(z, int prec):
    re_part = z.real
    im_part = z.imag
    im = "i" if im_part in (1.0, -1.0) else float_text(abs(im_part), prec) + "i"
    if re_part == 0:
        return ("-" if im_part < 0 else "") + im
    return "%s %s %s" % (float_text(re_part, prec), "-" if im_part < 0 else "+", im)


def describe(v, int prec):
    """
    How to show a result: a list of (kind, text) where kind is "exact", "approx", "text" or
    "dim". An exact value comes first; a decimal or scientific form follows when it helps.
    """
    if type(v) is str:
        return [("text", v)]
    if type(v) is int:
        parts = [("exact", int_text(v))]
        count = digit_count(abs(v))
        if count > 15:
            parts.append(("dim", "  ≈ %s  (%d digits)" % (int_sci(v, count), count)))
        return parts
    if type(v) is Fraction:
        parts = [("exact", "%s/%s" % (int_text(v.numerator), int_text(v.denominator)))]
        text, exact = decimal_text(v, prec)
        if len(text) > prec + 10 and exact:
            text, exact = sci_text(v, prec), False
        parts.append(("dim", "  =  " if exact else "  ≈  "))
        parts.append(("approx", text))
        return parts
    if type(v) is complex:
        whole = v.real.is_integer() and v.imag.is_integer()
        return [("exact" if whole else "approx", ("" if whole else "≈ ") + complex_text(v, prec))]
    if type(v) is float:
        if v.is_integer() and abs(v) < 1e15:
            return [("approx", "≈ " + str(int(v)))]
        return [("approx", "≈ " + float_text(v, prec))]
    return [("text", repr(v))]
