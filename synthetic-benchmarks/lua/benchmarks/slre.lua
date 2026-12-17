local SCALE_FACTOR = 1

-- Direct port of slre.c. A C pointer is a (buffer, index) pair; all regexes
-- are in RE (NUL terminated), the subject is in S. Indices are 1-based.

local SLRE_NO_MATCH = -1
local SLRE_UNEXPECTED_QUANTIFIER = -2
local SLRE_UNBALANCED_BRACKETS = -3
local SLRE_INTERNAL_ERROR = -4
local SLRE_INVALID_CHARACTER_SET = -5
local SLRE_INVALID_METACHARACTER = -6
local SLRE_CAPS_ARRAY_TOO_SMALL = -7
local SLRE_TOO_MANY_BRANCHES = -8
local SLRE_TOO_MANY_BRACKETS = -9

local MAX_BRANCHES = 4
local MAX_BRACKETS = 4
local IGNORE_CASE = 1

-- converts a string literal to a NUL terminated array of character codes
local function c_string(str)
    local buf = {}
    for i = 1, #str do
        buf[i] = string.byte(str, i)
    end
    buf[#str + 1] = 0
    return buf
end

local RE
local S

local metacharacters = c_string("^$().[]*+?|\\Ssd")
local ignore_case_prefix = c_string("(?i)")

local function isspace(c)
    return c == 32 or c == 9 or c == 10 or c == 11 or c == 12 or c == 13
end

local function tolower(c)
    if c >= 65 and c <= 90 then
        return c + 32
    end
    return c
end

local function isdigit(c)
    return c >= 48 and c <= 57
end

local function isxdigit(c)
    return isdigit(c) or (c >= 97 and c <= 102) or (c >= 65 and c <= 70)
end

local function memcmp(p1, p2, n)
    for i = 1, n do
        if p1[i] ~= p2[i] then
            return p1[i] - p2[i]
        end
    end
    return 0
end

local function strlen(s, start)
    local p = start
    while s[p] ~= 0 do
        p = p + 1
    end
    return p - start
end

local function is_metacharacter(c)
    local cur = 1
    while metacharacters[cur] ~= 0 do
        if c == metacharacters[cur] then
            return true
        end
        cur = cur + 1
    end
    return false
end

local function op_len(re)
    if RE[re] == 92 and RE[re + 1] == 120 then
        return 4
    end
    if RE[re] == 92 then
        return 2
    end
    return 1
end

local function set_len(re, re_len)
    local len = 0
    while len < re_len and RE[re + len] ~= 93 do
        len = len + op_len(re + len)
    end
    if len <= re_len then
        return len + 1
    end
    return -1
end

local function get_op_len(re, re_len)
    if RE[re] == 91 then
        return set_len(re + 1, re_len - 1) + 1
    end
    return op_len(re)
end

local function is_quantifier(re)
    return RE[re] == 42 or RE[re] == 43 or RE[re] == 63
end

local function toi(x)
    if isdigit(x) then
        return x - 48
    end
    return x - 87
end

local function hextoi(re)
    return (toi(tolower(RE[re])) << 4) | toi(tolower(RE[re + 1]))
end

local function match_op(re, s, info)
    local result = 0
    local c = RE[re]
    if c == 92 then -- '\\'
        local c1 = RE[re + 1]
        if c1 == 83 then -- 'S'
            if isspace(S[s]) then
                return SLRE_NO_MATCH
            end
            result = result + 1
        elseif c1 == 115 then -- 's'
            if not isspace(S[s]) then
                return SLRE_NO_MATCH
            end
            result = result + 1
        elseif c1 == 100 then -- 'd'
            if not isdigit(S[s]) then
                return SLRE_NO_MATCH
            end
            result = result + 1
        elseif c1 == 120 then -- 'x'
            if hextoi(re + 2) ~= S[s] then
                return SLRE_NO_MATCH
            end
            result = result + 1
        else
            if RE[re + 1] ~= S[s] then
                return SLRE_NO_MATCH
            end
            result = result + 1
        end
    elseif c == 124 then -- '|'
        return SLRE_INTERNAL_ERROR
    elseif c == 36 then -- '$'
        return SLRE_NO_MATCH
    elseif c == 46 then -- '.'
        result = result + 1
    else
        if (info.flags & IGNORE_CASE) ~= 0 then
            if tolower(RE[re]) ~= tolower(S[s]) then
                return SLRE_NO_MATCH
            end
        else
            if RE[re] ~= S[s] then
                return SLRE_NO_MATCH
            end
        end
        result = result + 1
    end
    return result
end

local function match_set(re, re_len, s, info)
    local len = 0
    local result = -1
    local invert = RE[re] == 94 -- '^'

    if invert then
        re = re + 1
        re_len = re_len - 1
    end

    while len <= re_len and RE[re + len] ~= 93 and result <= 0 do
        -- Support character range
        if RE[re + len] ~= 45 and RE[re + len + 1] == 45 and RE[re + len + 2] ~= 93 and RE[re + len + 2] ~= 0 then
            local match
            if info.flags ~= 0 then
                match = S[s] >= RE[re + len] and S[s] <= RE[re + len + 2]
            else
                match = tolower(S[s]) >= tolower(RE[re + len]) and tolower(S[s]) <= tolower(RE[re + len + 2])
            end
            result = match and 1 or 0
            len = len + 3
        else
            result = match_op(re + len, s, info)
            len = len + op_len(re + len)
        end
    end
    if (not invert and result > 0) or (invert and result <= 0) then
        return 1
    end
    return -1
end

local doh

local function bar(re, re_len, s, s_len, info, bi)
    -- i is offset in re, j is offset in s, bi is brackets index
    local i = 0
    local j = 0
    local n, step

    while i < re_len and j <= s_len do
        -- Handle quantifiers. Get the length of the chunk.
        if RE[re + i] == 40 then
            step = info.brackets[bi + 1].len + 2
        else
            step = get_op_len(re + i, re_len - i)
        end

        if is_quantifier(re + i) then
            return SLRE_UNEXPECTED_QUANTIFIER
        end
        if step <= 0 then
            return SLRE_INVALID_CHARACTER_SET
        end

        if i + step < re_len and is_quantifier(re + i + step) then
            if RE[re + i + step] == 63 then -- '?'
                local result = bar(re + i, step, s + j, s_len - j, info, bi)
                if result > 0 then
                    j = j + result
                end
                i = i + 1
            elseif RE[re + i + step] == 43 or RE[re + i + step] == 42 then -- '+', '*'
                local j2 = j
                local nj = j
                local n1
                local n2 = -1
                local non_greedy = false

                -- Points to the regexp code after the quantifier
                local ni = i + step + 1
                if ni < re_len and RE[re + ni] == 63 then
                    non_greedy = true
                    ni = ni + 1
                end

                repeat
                    n1 = bar(re + i, step, s + j2, s_len - j2, info, bi)
                    if n1 > 0 then
                        j2 = j2 + n1
                    end
                    if RE[re + i + step] == 43 and n1 < 0 then
                        break
                    end

                    if ni >= re_len then
                        -- After quantifier, there is nothing
                        nj = j2
                    else
                        -- slre.c changes s_len here, too
                        s_len = s_len - j2
                        n2 = bar(re + ni, re_len - ni, s + j2, s_len, info, bi)
                        if n2 >= 0 then
                            -- Regex after quantifier matched
                            nj = j2 + n2
                        end
                    end
                    if nj > j and non_greedy then
                        break
                    end
                until n1 <= 0

                if n1 < 0 and RE[re + i + step] == 42 then
                    n2 = bar(re + ni, re_len - ni, s + j, s_len - j, info, bi)
                    if n2 > 0 then
                        nj = j + n2
                    end
                end

                if RE[re + i + step] == 43 and nj == j then
                    return SLRE_NO_MATCH
                end

                -- If while loop body above was not executed for the *
                -- quantifier, make sure the rest of the regex matches
                if nj == j and ni < re_len and n2 < 0 then
                    return SLRE_NO_MATCH
                end

                -- Returning here cause we've matched the rest of RE already
                return nj
            end
        else
            local c = RE[re + i]
            if c == 91 then -- '['
                n = match_set(re + i + 1, re_len - (i + 2), s + j, info)
                if n <= 0 then
                    return SLRE_NO_MATCH
                end
                j = j + n
            elseif c == 40 then -- '('
                n = SLRE_NO_MATCH
                bi = bi + 1
                if bi >= info.num_brackets then
                    return SLRE_INTERNAL_ERROR
                end

                if re_len - (i + step) <= 0 then
                    -- Nothing follows brackets
                    n = doh(s + j, s_len - j, info, bi)
                else
                    local j2 = 0
                    while j2 <= s_len - j do
                        n = doh(s + j, s_len - (j + j2), info, bi)
                        if n >= 0 and bar(re + i + step, re_len - (i + step), s + j + n, s_len - (j + n), info, bi) >= 0 then
                            break
                        end
                        j2 = j2 + 1
                    end
                end

                if n < 0 then
                    return n
                end
                if info.caps ~= nil then
                    info.caps[bi].ptr = s + j
                    info.caps[bi].len = n
                end
                j = j + n
            elseif c == 94 then -- '^'
                if j ~= 0 then
                    return SLRE_NO_MATCH
                end
            elseif c == 36 then -- '$'
                if j ~= s_len then
                    return SLRE_NO_MATCH
                end
            else
                if j >= s_len then
                    return SLRE_NO_MATCH
                end
                n = match_op(re + i, s + j, info)
                if n <= 0 then
                    return n
                end
                j = j + n
            end
        end
        i = i + step
    end

    return j
end

-- Process branch points
doh = function(s, s_len, info, bi)
    local b = info.brackets[bi]
    local i = 0
    local len, result, p

    repeat
        if i == 0 then
            p = b.ptr
        else
            p = info.branches[b.branches + i - 1].schlong + 1
        end
        if b.num_branches == 0 then
            len = b.len
        elseif i == b.num_branches then
            len = b.ptr + b.len - p
        else
            len = info.branches[b.branches + i].schlong - p
        end
        result = bar(p, len, s, s_len, info, bi)
        local again = result <= 0 and i < b.num_branches
        i = i + 1
    until not again -- At least 1 iteration

    return result
end

local function baz(s, s_len, info)
    local result = -1
    local is_anchored = RE[info.brackets[0].ptr] == 94

    for i = 0, s_len do
        result = doh(s + i, s_len - i, info, 0)
        if result >= 0 then
            result = result + i
            break
        end
        if is_anchored then
            break
        end
    end

    return result
end

local function setup_branch_points(info)
    -- First, sort branches. Must be stable, no qsort. Use bubble algo.
    for i = 0, info.num_branches - 1 do
        for j = i + 1, info.num_branches - 1 do
            if info.branches[i].bracket_index > info.branches[j].bracket_index then
                local tmp = info.branches[i]
                info.branches[i] = info.branches[j]
                info.branches[j] = tmp
            end
        end
    end

    -- For each bracket, set their branch points.
    local j = 0
    for i = 0, info.num_brackets - 1 do
        info.brackets[i].num_branches = 0
        info.brackets[i].branches = j
        while j < info.num_branches and info.branches[j].bracket_index == i do
            info.brackets[i].num_branches = info.brackets[i].num_branches + 1
            j = j + 1
        end
    end
end

local function foo(re, re_len, s, s_len, info)
    local i = 0
    local step
    local depth = 0

    -- First bracket captures everything
    info.brackets[0].ptr = re
    info.brackets[0].len = re_len
    info.num_brackets = 1

    -- Make a single pass over regex string, memorize brackets and branches
    while i < re_len do
        step = get_op_len(re + i, re_len - i)
        local c = RE[re + i]

        if c == 124 then -- '|'
            if info.num_branches >= MAX_BRANCHES then
                return SLRE_TOO_MANY_BRANCHES
            end
            if info.brackets[info.num_brackets - 1].len == -1 then
                info.branches[info.num_branches].bracket_index = info.num_brackets - 1
            else
                info.branches[info.num_branches].bracket_index = depth
            end
            info.branches[info.num_branches].schlong = re + i
            info.num_branches = info.num_branches + 1
        elseif c == 92 then -- '\\'
            if i >= re_len - 1 then
                return SLRE_INVALID_METACHARACTER
            end
            if RE[re + i + 1] == 120 then
                -- Hex digit specification must follow
                if i >= re_len - 3 then
                    return SLRE_INVALID_METACHARACTER
                end
                if not (isxdigit(RE[re + i + 2]) and isxdigit(RE[re + i + 3])) then
                    return SLRE_INVALID_METACHARACTER
                end
            else
                if not is_metacharacter(RE[re + i + 1]) then
                    return SLRE_INVALID_METACHARACTER
                end
            end
        elseif c == 40 then -- '('
            if info.num_brackets >= MAX_BRACKETS then
                return SLRE_TOO_MANY_BRACKETS
            end
            depth = depth + 1 -- Order is important here. Depth increments first.
            info.brackets[info.num_brackets].ptr = re + i + 1
            info.brackets[info.num_brackets].len = -1
            info.num_brackets = info.num_brackets + 1
            if info.num_caps > 0 and info.num_brackets - 1 > info.num_caps then
                return SLRE_CAPS_ARRAY_TOO_SMALL
            end
        elseif c == 41 then -- ')'
            local ind
            if info.brackets[info.num_brackets - 1].len == -1 then
                ind = info.num_brackets - 1
            else
                ind = depth
            end
            info.brackets[ind].len = re + i - info.brackets[ind].ptr
            depth = depth - 1
            if depth < 0 then
                return SLRE_UNBALANCED_BRACKETS
            end
            if i > 0 and RE[re + i - 1] == 40 then
                return SLRE_NO_MATCH
            end
        end
        i = i + step
    end

    if depth ~= 0 then
        return SLRE_UNBALANCED_BRACKETS
    end
    setup_branch_points(info)

    return baz(s, s_len, info)
end

-- struct regex_info is on the stack in slre.c: one object, reused
local regex_info = {
    brackets = {},
    num_brackets = 0,
    branches = {},
    num_branches = 0,
    caps = nil,
    num_caps = 0,
    flags = 0
}
for i = 0, MAX_BRACKETS - 1 do
    regex_info.brackets[i] = {ptr = 0, len = 0, branches = 0, num_branches = 0}
end
for i = 0, MAX_BRANCHES - 1 do
    regex_info.branches[i] = {bracket_index = 0, schlong = 0}
end

local function slre_match(regexp, s, s_len, caps, num_caps)
    local info = regex_info
    local re = 1
    RE = regexp
    S = s

    -- Initialize info structure
    info.flags = 0
    info.num_brackets = 0
    info.num_branches = 0
    info.num_caps = num_caps
    info.caps = caps

    -- Handle regexp flags. At the moment, only 'i' is supported
    if memcmp(regexp, ignore_case_prefix, 4) == 0 then
        info.flags = info.flags | IGNORE_CASE
        re = re + 4
    end

    return foo(re, strlen(RE, re), 1, s_len, info)
end

local text = c_string("abbbababaabccababcacbcbcbabbabcbabcabcbbcbbac")
local regex1 = c_string("(ab)+")
local regex2 = c_string("(b.+)+")
local regex3 = c_string("a[ab]*")
local regex4 = c_string("([ab^c][ab^c])+")
local captures = {{ptr = 0, len = 0}}

local function initialise_benchmark()
end

local function benchmark_body(lsf)
    local ret = 0
    for _ = 1, lsf do
        local len = strlen(text, 1)
        ret = 0

        ret = ret + slre_match(regex1, text, len, captures, 1)
        ret = ret + slre_match(regex2, text, len, captures, 1)
        ret = ret + slre_match(regex3, text, len, captures, 1)
        ret = ret + slre_match(regex4, text, len, captures, 1)
    end

    return ret
end

local function verify_benchmark(r)
    return 102 == r
end

local function benchmark()
    initialise_benchmark()
    local res = benchmark_body(SCALE_FACTOR)
    return verify_benchmark(res)
end

return benchmark()
