#!/usr/bin/env python3
"""Generate libc/src/math/MathTables.inc (hex-float long double tables).

Usage: python3 tools/gen_math_tables.py > libc/src/math/MathTables.inc
"""
from decimal import Decimal, getcontext
from fractions import Fraction

NB = 17600
getcontext().prec = 120


def arctan_inv(n, bits):
    one = 1 << bits
    x = one // n
    n2 = n * n
    s = 0
    k = 0
    term = x
    while term:
        s += term // (2 * k + 1) * (1 if k % 2 == 0 else -1)
        term //= n2
        k += 1
    return s


pi_int = 4 * (4 * arctan_inv(5, NB + 64) - arctan_inv(239, NB + 64))
PI = Fraction(pi_int, 1 << (NB + 64))


def dec_frac(d):
    return Fraction(d)


def split(value, widths):
    """Split a positive Fraction into pieces of the given mantissa widths."""
    out = []
    rem = value
    for w in widths:
        if rem == 0:
            out.append(Fraction(0))
            continue
        e = 0
        v = abs(rem)
        # find e with 2^e <= v < 2^(e+1)
        e = v.numerator.bit_length() - v.denominator.bit_length()
        if Fraction(2) ** e > v:
            e -= 1
        elif Fraction(2) ** (e + 1) <= v:
            e += 1
        scale = Fraction(2) ** (e - (w - 1))
        m = int(v / scale)  # truncate
        piece = m * scale
        if rem < 0:
            piece = -piece
        out.append(piece)
        rem -= piece
    return out


def lit(frac):
    if frac == 0:
        return "0.0L"
    sign = "-" if frac < 0 else ""
    v = abs(frac)
    e = v.numerator.bit_length() - v.denominator.bit_length()
    if Fraction(2) ** e > v:
        e -= 1
    elif Fraction(2) ** (e + 1) <= v:
        e += 1
    m = v / (Fraction(2) ** (e - 63))
    assert m.denominator == 1, "piece not 64-bit exact"
    m = int(m)
    # hex mantissa: 64 bits = 16 hex digits; write 0x<m>p<e-63>
    return "%s0x%xp%dL" % (sign, m, e - 63)


def emit(name, value, widths, doc):
    pieces = split(value, widths)
    for i, p in enumerate(pieces):
        print("/// @brief %s Part %d." % (doc.rstrip('.'), i + 1))
        print("inline constexpr LD k%s%d = %s;" % (name, i + 1, lit(p)))


def emit1(name, value, doc):
    emit(name, value, [64, 64], doc)


half_pi = PI / 2
# Cody-Waite pieces of pi/2.
emit("PiO2P", half_pi, [40, 40, 40, 64, 64], "Pieces of pi divided by two for argument reduction.")
emit("PiP", PI, [64, 64], "High and low parts of pi.")
inv_pio2 = 1 / half_pi
emit1("InvPiO2P", inv_pio2, "Two divided by pi.")

D = Decimal
ln2 = D(2).ln()
ln10 = D(10).ln()
log2e = D(1) / ln2
log2_10 = ln10 / ln2
log10_2 = ln2 / ln10
emit("Ln2P", dec_frac(ln2), [40, 64, 64], "Pieces of the natural logarithm of two.")
emit1("Log2eP", dec_frac(log2e), "Base-2 logarithm of e.")
emit("Log2of10P", dec_frac(log2_10), [64, 64], "Base-2 logarithm of ten.")
emit1("Log10of2P", dec_frac(log10_2), "Base-10 logarithm of two.")
emit("Log10of2Q", dec_frac(log10_2), [40, 64, 64], "Reduction pieces of the base-10 logarithm of two.")
emit("Ln10P", dec_frac(ln10), [64, 64], "Natural logarithm of ten.")
sqrtpi = D(PI.numerator).__truediv__(D(PI.denominator)).sqrt() if False else None
pi_dec = D(PI.numerator) / D(PI.denominator)
emit1("TwoOverSqrtPiP", dec_frac(2 / pi_dec.sqrt()), "Two divided by square root of pi.")
emit1("HalfLn2PiP", dec_frac((2 * pi_dec).ln() / 2), "Half the natural logarithm of two pi.")
emit1("Sqrt3P", dec_frac(D(3).sqrt()), "Square root of three.")

# Euler-Mascheroni constant.
euler = D("0.57721566490153286060651209008240243104215933593992359880576723488486772677766467093694706329174674951463144724980708248096050401448654283622417399764492353625350033374293733773767394279259525824709491600873520394816567085323315177661152862119950150798479374508570574002992135478614669402960432542151905877553526733139925401296742051375413954911168510280798423487758720503843109399736137255306088933126760017247953783675927135157722610273492913940798430103417771778088154957066107501016191663340152278935867965497252036212879226555953669628176388792726801324310104765059637039473949576389065729679296010090151251959509222435014093498712282479497471956469763185066761290638110518241974448678363808617494551698927923018773910729457815543160050021828440960537724342032854783670151773943987003023703395183286900015581939880427074115422278197")
emit1("EulerP", dec_frac(euler), "Euler-Mascheroni constant.")

# Bernoulli numbers B2k / (2k (2k-1)) for the Stirling series.
def bernoulli(n):
    A = [Fraction(0)] * (n + 1)
    B = []
    for m in range(n + 1):
        A[m] = Fraction(1, m + 1)
        for j in range(m, 0, -1):
            A[j - 1] = j * (A[j - 1] - A[j])
        B.append(A[0])
    return B


B = bernoulli(40)
print("/// @brief Coefficients of the Stirling series for the log-gamma function.")
print("inline constexpr LD kStirling[] = {")
for k in range(1, 17):
    c = B[2 * k] / (2 * k * (2 * k - 1))
    # round to 64-bit LD
    v = c
    sgn = -1 if v < 0 else 1
    pieces = split(abs(v), [64])
    print("    %s," % lit(sgn * pieces[0]))
print("};")

# 2/pi bit table (words of 32 bits after the binary point), covers 16600+ bits.
two_over_pi = 1 / half_pi  # 2/pi
nwords = 530
val = two_over_pi * (1 << (32 * nwords))
w = int(val)
words = []
for i in range(nwords):
    words.append((w >> (32 * (nwords - 1 - i))) & 0xFFFFFFFF)
print("/// @brief Binary digits of two divided by pi in 32-bit words.")
print("inline constexpr uint32_t kTwoOverPiBits[%d] = {" % nwords)
line = "   "
for i, x in enumerate(words):
    line += " 0x%08xU," % x
    if (i + 1) % 6 == 0:
        print(line)
        line = "   "
if line.strip():
    print(line)
print("};")


def zeta(s, n=70):
    from math import factorial
    dk = []
    for k in range(n + 1):
        tot = Fraction(0)
        for i in range(k + 1):
            tot += Fraction(factorial(n + i - 1) * 4 ** i, factorial(n - i) * factorial(2 * i))
        dk.append(n * tot)
    dn = dk[n]
    total = Decimal(0)
    for k in range(n):
        term = dk[k] - dn
        total += (-1) ** k * Decimal(term.numerator) / Decimal(term.denominator) / (Decimal(k + 1) ** s)
    return -total / (Decimal(dn.numerator) / Decimal(dn.denominator) * (1 - Decimal(2) ** (1 - s)))


print("/// @brief Taylor coefficients of log-gamma around one: zeta(k) / k for k = 2 to 26.")
print("inline constexpr LD kLgammaTaylor[] = {")
for k in range(2, 27):
    z = zeta(k)
    c = Fraction(z) / k
    p = split(abs(c), [64])
    print("    %s," % lit(p[0]))
print("};")
