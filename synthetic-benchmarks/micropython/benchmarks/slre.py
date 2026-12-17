SCALE_FACTOR = 1

# Direct port of slre.c. A C pointer is a (buffer, index) pair; all regexes
# are in RE (NUL terminated), the subject is in S.

SLRE_NO_MATCH = -1
SLRE_UNEXPECTED_QUANTIFIER = -2
SLRE_UNBALANCED_BRACKETS = -3
SLRE_INTERNAL_ERROR = -4
SLRE_INVALID_CHARACTER_SET = -5
SLRE_INVALID_METACHARACTER = -6
SLRE_CAPS_ARRAY_TOO_SMALL = -7
SLRE_TOO_MANY_BRANCHES = -8
SLRE_TOO_MANY_BRACKETS = -9

MAX_BRANCHES = 4
MAX_BRACKETS = 4
IGNORE_CASE = 1

RE = None
S = None

metacharacters = b"^$().[]*+?|\\Ssd\0"
ignore_case_prefix = b"(?i)\0"


class BracketPair:
    def __init__(self):
        self.ptr = 0
        self.len = 0
        self.branches = 0
        self.num_branches = 0


class Branch:
    def __init__(self):
        self.bracket_index = 0
        self.schlong = 0


class Capture:
    def __init__(self):
        self.ptr = 0
        self.len = 0


class RegexInfo:
    def __init__(self):
        self.brackets = [BracketPair() for _ in range(MAX_BRACKETS)]
        self.num_brackets = 0
        self.branches = [Branch() for _ in range(MAX_BRANCHES)]
        self.num_branches = 0
        self.caps = None
        self.num_caps = 0
        self.flags = 0


def isspace(c):
    return c == 32 or c == 9 or c == 10 or c == 11 or c == 12 or c == 13


def tolower(c):
    return c + 32 if (c >= 65 and c <= 90) else c


def isdigit(c):
    return c >= 48 and c <= 57


def isxdigit(c):
    return isdigit(c) or (c >= 97 and c <= 102) or (c >= 65 and c <= 70)


def memcmp(p1, p2, n):
    for i in range(n):
        if p1[i] != p2[i]:
            return p1[i] - p2[i]
    return 0


def strlen(s, start):
    p = start
    while s[p]:
        p += 1
    return p - start


def is_metacharacter(c):
    cur = 0
    while metacharacters[cur]:
        if c == metacharacters[cur]:
            return True
        cur += 1
    return False


def op_len(re):
    if RE[re] == 92 and RE[re + 1] == 120:
        return 4
    return 2 if RE[re] == 92 else 1


def set_len(re, re_len):
    length = 0
    while length < re_len and RE[re + length] != 93:
        length += op_len(re + length)
    return length + 1 if length <= re_len else -1


def get_op_len(re, re_len):
    return set_len(re + 1, re_len - 1) + 1 if RE[re] == 91 else op_len(re)


def is_quantifier(re):
    return RE[re] == 42 or RE[re] == 43 or RE[re] == 63


def toi(x):
    return x - 48 if isdigit(x) else x - 87


def hextoi(re):
    return (toi(tolower(RE[re])) << 4) | toi(tolower(RE[re + 1]))


def match_op(re, s, info):
    result = 0
    c = RE[re]
    if c == 92:  # '\\'
        c1 = RE[re + 1]
        if c1 == 83:  # 'S'
            if isspace(S[s]):
                return SLRE_NO_MATCH
            result += 1
        elif c1 == 115:  # 's'
            if not isspace(S[s]):
                return SLRE_NO_MATCH
            result += 1
        elif c1 == 100:  # 'd'
            if not isdigit(S[s]):
                return SLRE_NO_MATCH
            result += 1
        elif c1 == 120:  # 'x'
            if hextoi(re + 2) != S[s]:
                return SLRE_NO_MATCH
            result += 1
        else:
            if RE[re + 1] != S[s]:
                return SLRE_NO_MATCH
            result += 1
    elif c == 124:  # '|'
        return SLRE_INTERNAL_ERROR
    elif c == 36:  # '$'
        return SLRE_NO_MATCH
    elif c == 46:  # '.'
        result += 1
    else:
        if info.flags & IGNORE_CASE:
            if tolower(RE[re]) != tolower(S[s]):
                return SLRE_NO_MATCH
        else:
            if RE[re] != S[s]:
                return SLRE_NO_MATCH
        result += 1
    return result


def match_set(re, re_len, s, info):
    length = 0
    result = -1
    invert = RE[re] == 94  # '^'

    if invert:
        re += 1
        re_len -= 1

    while length <= re_len and RE[re + length] != 93 and result <= 0:
        # Support character range
        if (RE[re + length] != 45 and RE[re + length + 1] == 45
                and RE[re + length + 2] != 93 and RE[re + length + 2] != 0):
            if info.flags:
                match = S[s] >= RE[re + length] and S[s] <= RE[re + length + 2]
            else:
                match = (tolower(S[s]) >= tolower(RE[re + length])
                         and tolower(S[s]) <= tolower(RE[re + length + 2]))
            result = 1 if match else 0
            length += 3
        else:
            result = match_op(re + length, s, info)
            length += op_len(re + length)
    return 1 if (not invert and result > 0) or (invert and result <= 0) else -1


def bar(re, re_len, s, s_len, info, bi):
    # i is offset in re, j is offset in s, bi is brackets index
    i = 0
    j = 0

    while i < re_len and j <= s_len:
        # Handle quantifiers. Get the length of the chunk.
        if RE[re + i] == 40:
            step = info.brackets[bi + 1].len + 2
        else:
            step = get_op_len(re + i, re_len - i)

        if is_quantifier(re + i):
            return SLRE_UNEXPECTED_QUANTIFIER
        if step <= 0:
            return SLRE_INVALID_CHARACTER_SET

        if i + step < re_len and is_quantifier(re + i + step):
            if RE[re + i + step] == 63:  # '?'
                result = bar(re + i, step, s + j, s_len - j, info, bi)
                j += result if result > 0 else 0
                i += 1
            elif RE[re + i + step] == 43 or RE[re + i + step] == 42:  # '+', '*'
                j2 = j
                nj = j
                n2 = -1
                non_greedy = False

                # Points to the regexp code after the quantifier
                ni = i + step + 1
                if ni < re_len and RE[re + ni] == 63:
                    non_greedy = True
                    ni += 1

                while True:
                    n1 = bar(re + i, step, s + j2, s_len - j2, info, bi)
                    if n1 > 0:
                        j2 += n1
                    if RE[re + i + step] == 43 and n1 < 0:
                        break

                    if ni >= re_len:
                        # After quantifier, there is nothing
                        nj = j2
                    else:
                        # slre.c changes s_len here, too
                        s_len = s_len - j2
                        n2 = bar(re + ni, re_len - ni, s + j2, s_len, info, bi)
                        if n2 >= 0:
                            # Regex after quantifier matched
                            nj = j2 + n2
                    if nj > j and non_greedy:
                        break
                    if n1 <= 0:
                        break

                if n1 < 0 and RE[re + i + step] == 42:
                    n2 = bar(re + ni, re_len - ni, s + j, s_len - j, info, bi)
                    if n2 > 0:
                        nj = j + n2

                if RE[re + i + step] == 43 and nj == j:
                    return SLRE_NO_MATCH

                # If while loop body above was not executed for the *
                # quantifier, make sure the rest of the regex matches
                if nj == j and ni < re_len and n2 < 0:
                    return SLRE_NO_MATCH

                # Returning here cause we've matched the rest of RE already
                return nj
            i += step
            continue

        if RE[re + i] == 91:  # '['
            n = match_set(re + i + 1, re_len - (i + 2), s + j, info)
            if n <= 0:
                return SLRE_NO_MATCH
            j += n
        elif RE[re + i] == 40:  # '('
            n = SLRE_NO_MATCH
            bi += 1
            if bi >= info.num_brackets:
                return SLRE_INTERNAL_ERROR

            if re_len - (i + step) <= 0:
                # Nothing follows brackets
                n = doh(s + j, s_len - j, info, bi)
            else:
                j2 = 0
                while j2 <= s_len - j:
                    n = doh(s + j, s_len - (j + j2), info, bi)
                    if n >= 0 and bar(re + i + step, re_len - (i + step),
                                      s + j + n, s_len - (j + n), info, bi) >= 0:
                        break
                    j2 += 1

            if n < 0:
                return n
            if info.caps is not None:
                info.caps[bi - 1].ptr = s + j
                info.caps[bi - 1].len = n
            j += n
        elif RE[re + i] == 94:  # '^'
            if j != 0:
                return SLRE_NO_MATCH
        elif RE[re + i] == 36:  # '$'
            if j != s_len:
                return SLRE_NO_MATCH
        else:
            if j >= s_len:
                return SLRE_NO_MATCH
            n = match_op(re + i, s + j, info)
            if n <= 0:
                return n
            j += n
        i += step

    return j


# Process branch points
def doh(s, s_len, info, bi):
    b = info.brackets[bi]
    i = 0

    while True:
        if i == 0:
            p = b.ptr
        else:
            p = info.branches[b.branches + i - 1].schlong + 1
        if b.num_branches == 0:
            length = b.len
        elif i == b.num_branches:
            length = b.ptr + b.len - p
        else:
            length = info.branches[b.branches + i].schlong - p
        result = bar(p, length, s, s_len, info, bi)
        if not (result <= 0 and i < b.num_branches):  # At least 1 iteration
            break
        i += 1

    return result


def baz(s, s_len, info):
    result = -1
    is_anchored = RE[info.brackets[0].ptr] == 94

    for i in range(s_len + 1):
        result = doh(s + i, s_len - i, info, 0)
        if result >= 0:
            result += i
            break
        if is_anchored:
            break

    return result


def setup_branch_points(info):
    # First, sort branches. Must be stable, no qsort. Use bubble algo.
    for i in range(info.num_branches):
        for j in range(i + 1, info.num_branches):
            if info.branches[i].bracket_index > info.branches[j].bracket_index:
                tmp = info.branches[i]
                info.branches[i] = info.branches[j]
                info.branches[j] = tmp

    # For each bracket, set their branch points.
    j = 0
    for i in range(info.num_brackets):
        info.brackets[i].num_branches = 0
        info.brackets[i].branches = j
        while j < info.num_branches and info.branches[j].bracket_index == i:
            info.brackets[i].num_branches += 1
            j += 1


def foo(re, re_len, s, s_len, info):
    i = 0
    depth = 0

    # First bracket captures everything
    info.brackets[0].ptr = re
    info.brackets[0].len = re_len
    info.num_brackets = 1

    # Make a single pass over regex string, memorize brackets and branches
    while i < re_len:
        step = get_op_len(re + i, re_len - i)

        if RE[re + i] == 124:  # '|'
            if info.num_branches >= MAX_BRANCHES:
                return SLRE_TOO_MANY_BRANCHES
            if info.brackets[info.num_brackets - 1].len == -1:
                info.branches[info.num_branches].bracket_index = info.num_brackets - 1
            else:
                info.branches[info.num_branches].bracket_index = depth
            info.branches[info.num_branches].schlong = re + i
            info.num_branches += 1
        elif RE[re + i] == 92:  # '\\'
            if i >= re_len - 1:
                return SLRE_INVALID_METACHARACTER
            if RE[re + i + 1] == 120:
                # Hex digit specification must follow
                if i >= re_len - 3:
                    return SLRE_INVALID_METACHARACTER
                if not (isxdigit(RE[re + i + 2]) and isxdigit(RE[re + i + 3])):
                    return SLRE_INVALID_METACHARACTER
            else:
                if not is_metacharacter(RE[re + i + 1]):
                    return SLRE_INVALID_METACHARACTER
        elif RE[re + i] == 40:  # '('
            if info.num_brackets >= MAX_BRACKETS:
                return SLRE_TOO_MANY_BRACKETS
            depth += 1  # Order is important here. Depth increments first.
            info.brackets[info.num_brackets].ptr = re + i + 1
            info.brackets[info.num_brackets].len = -1
            info.num_brackets += 1
            if info.num_caps > 0 and info.num_brackets - 1 > info.num_caps:
                return SLRE_CAPS_ARRAY_TOO_SMALL
        elif RE[re + i] == 41:  # ')'
            if info.brackets[info.num_brackets - 1].len == -1:
                ind = info.num_brackets - 1
            else:
                ind = depth
            info.brackets[ind].len = re + i - info.brackets[ind].ptr
            depth -= 1
            if depth < 0:
                return SLRE_UNBALANCED_BRACKETS
            if i > 0 and RE[re + i - 1] == 40:
                return SLRE_NO_MATCH
        i += step

    if depth != 0:
        return SLRE_UNBALANCED_BRACKETS
    setup_branch_points(info)

    return baz(s, s_len, info)


# struct regex_info is on the stack in slre.c: one object, reused
regex_info = RegexInfo()


def slre_match(regexp, s, s_len, caps, num_caps):
    global RE, S
    info = regex_info
    re = 0
    RE = regexp
    S = s

    # Initialize info structure
    info.flags = 0
    info.num_brackets = 0
    info.num_branches = 0
    info.num_caps = num_caps
    info.caps = caps

    # Handle regexp flags. At the moment, only 'i' is supported
    if memcmp(regexp, ignore_case_prefix, 4) == 0:
        info.flags |= IGNORE_CASE
        re += 4

    return foo(re, strlen(RE, re), 0, s_len, info)


text = b"abbbababaabccababcacbcbcbabbabcbabcabcbbcbbac\0"
regex1 = b"(ab)+\0"
regex2 = b"(b.+)+\0"
regex3 = b"a[ab]*\0"
regex4 = b"([ab^c][ab^c])+\0"
captures = [Capture()]


def initialise_benchmark():
    pass


def benchmark_body(lsf):
    ret = 0

    for _ in range(lsf):
        length = strlen(text, 0)
        ret = 0

        ret += slre_match(regex1, text, length, captures, 1)
        ret += slre_match(regex2, text, length, captures, 1)
        ret += slre_match(regex3, text, length, captures, 1)
        ret += slre_match(regex4, text, length, captures, 1)

    return ret


def verify_benchmark(r):
    return 102 == r


def benchmark():
    initialise_benchmark()
    res = benchmark_body(SCALE_FACTOR)
    return verify_benchmark(res)
