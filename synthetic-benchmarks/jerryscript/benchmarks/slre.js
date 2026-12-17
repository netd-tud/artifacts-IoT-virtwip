var SCALE_FACTOR = 1;

// Direct port of slre.c. A C pointer is a (buffer, index) pair; all regexes
// are in RE (NUL terminated), the subject is in S.

var SLRE_NO_MATCH = -1;
var SLRE_UNEXPECTED_QUANTIFIER = -2;
var SLRE_UNBALANCED_BRACKETS = -3;
var SLRE_INTERNAL_ERROR = -4;
var SLRE_INVALID_CHARACTER_SET = -5;
var SLRE_INVALID_METACHARACTER = -6;
var SLRE_CAPS_ARRAY_TOO_SMALL = -7;
var SLRE_TOO_MANY_BRANCHES = -8;
var SLRE_TOO_MANY_BRACKETS = -9;

var MAX_BRANCHES = 4;
var MAX_BRACKETS = 4;
var IGNORE_CASE = 1;

// converts a string literal to a NUL terminated array of character codes
function cString(str) {
  var buf = [];
  for (var i = 0; i < str.length; i++) {
    buf[i] = str.charCodeAt(i);
  }
  buf[str.length] = 0;
  return buf;
}

var RE;
var S;

var metacharacters = cString("^$().[]*+?|\\Ssd");
var ignoreCasePrefix = cString("(?i)");

function isspace(c) {
  return c === 32 || c === 9 || c === 10 || c === 11 || c === 12 || c === 13;
}

function tolower(c) {
  return (c >= 65 && c <= 90) ? c + 32 : c;
}

function isdigit(c) {
  return c >= 48 && c <= 57;
}

function isxdigit(c) {
  return isdigit(c) || (c >= 97 && c <= 102) || (c >= 65 && c <= 70);
}

function memcmp(p1, p2, n) {
  for (var i = 0; i < n; i++) {
    if (p1[i] !== p2[i]) {
      return p1[i] - p2[i];
    }
  }
  return 0;
}

function strlen(s, start) {
  var p = start;
  while (s[p] !== 0) {
    p++;
  }
  return p - start;
}

function is_metacharacter(c) {
  for (var cur = 0; metacharacters[cur] !== 0; cur++) {
    if (c === metacharacters[cur]) {
      return true;
    }
  }
  return false;
}

function op_len(re) {
  return RE[re] === 92 && RE[re + 1] === 120 ? 4 : RE[re] === 92 ? 2 : 1;
}

function set_len(re, re_len) {
  var len = 0;
  while (len < re_len && RE[re + len] !== 93) {
    len += op_len(re + len);
  }
  return len <= re_len ? len + 1 : -1;
}

function get_op_len(re, re_len) {
  return RE[re] === 91 ? set_len(re + 1, re_len - 1) + 1 : op_len(re);
}

function is_quantifier(re) {
  return RE[re] === 42 || RE[re] === 43 || RE[re] === 63;
}

function toi(x) {
  return isdigit(x) ? x - 48 : x - 87;
}

function hextoi(re) {
  return (toi(tolower(RE[re])) << 4) | toi(tolower(RE[re + 1]));
}

function match_op(re, s, info) {
  var result = 0;
  switch (RE[re]) {
    case 92: // '\\'
      switch (RE[re + 1]) {
        case 83: // 'S'
          if (isspace(S[s])) {
            return SLRE_NO_MATCH;
          }
          result++;
          break;
        case 115: // 's'
          if (!isspace(S[s])) {
            return SLRE_NO_MATCH;
          }
          result++;
          break;
        case 100: // 'd'
          if (!isdigit(S[s])) {
            return SLRE_NO_MATCH;
          }
          result++;
          break;
        case 120: // 'x'
          if (hextoi(re + 2) !== S[s]) {
            return SLRE_NO_MATCH;
          }
          result++;
          break;
        default:
          if (RE[re + 1] !== S[s]) {
            return SLRE_NO_MATCH;
          }
          result++;
          break;
      }
      break;
    case 124: // '|'
      return SLRE_INTERNAL_ERROR;
    case 36: // '$'
      return SLRE_NO_MATCH;
    case 46: // '.'
      result++;
      break;
    default:
      if (info.flags & IGNORE_CASE) {
        if (tolower(RE[re]) !== tolower(S[s])) {
          return SLRE_NO_MATCH;
        }
      } else {
        if (RE[re] !== S[s]) {
          return SLRE_NO_MATCH;
        }
      }
      result++;
      break;
  }
  return result;
}

function match_set(re, re_len, s, info) {
  var len = 0;
  var result = -1;
  var invert = RE[re] === 94; // '^'

  if (invert) {
    re++;
    re_len--;
  }

  while (len <= re_len && RE[re + len] !== 93 && result <= 0) {
    // Support character range
    if (RE[re + len] !== 45 && RE[re + len + 1] === 45 && RE[re + len + 2] !== 93 && RE[re + len + 2] !== 0) {
      var match = info.flags ? S[s] >= RE[re + len] && S[s] <= RE[re + len + 2]
                             : tolower(S[s]) >= tolower(RE[re + len]) &&
                               tolower(S[s]) <= tolower(RE[re + len + 2]);
      result = match ? 1 : 0;
      len += 3;
    } else {
      result = match_op(re + len, s, info);
      len += op_len(re + len);
    }
  }
  return (!invert && result > 0) || (invert && result <= 0) ? 1 : -1;
}

function bar(re, re_len, s, s_len, info, bi) {
  // i is offset in re, j is offset in s, bi is brackets index
  var i, j, n, step, j2;

  for (i = j = 0; i < re_len && j <= s_len; i += step) {
    // Handle quantifiers. Get the length of the chunk.
    step = RE[re + i] === 40 ? info.brackets[bi + 1].len + 2 : get_op_len(re + i, re_len - i);

    if (is_quantifier(re + i)) {
      return SLRE_UNEXPECTED_QUANTIFIER;
    }
    if (step <= 0) {
      return SLRE_INVALID_CHARACTER_SET;
    }

    if (i + step < re_len && is_quantifier(re + i + step)) {
      if (RE[re + i + step] === 63) { // '?'
        var result = bar(re + i, step, s + j, s_len - j, info, bi);
        j += result > 0 ? result : 0;
        i++;
      } else if (RE[re + i + step] === 43 || RE[re + i + step] === 42) { // '+', '*'
        var nj = j;
        var n1;
        var n2 = -1;
        var non_greedy = false;
        j2 = j;

        // Points to the regexp code after the quantifier
        var ni = i + step + 1;
        if (ni < re_len && RE[re + ni] === 63) {
          non_greedy = true;
          ni++;
        }

        do {
          n1 = bar(re + i, step, s + j2, s_len - j2, info, bi);
          if (n1 > 0) {
            j2 += n1;
          }
          if (RE[re + i + step] === 43 && n1 < 0) {
            break;
          }

          if (ni >= re_len) {
            // After quantifier, there is nothing
            nj = j2;
          } else {
            // slre.c changes s_len here, too
            s_len = s_len - j2;
            n2 = bar(re + ni, re_len - ni, s + j2, s_len, info, bi);
            if (n2 >= 0) {
              // Regex after quantifier matched
              nj = j2 + n2;
            }
          }
          if (nj > j && non_greedy) {
            break;
          }
        } while (n1 > 0);

        if (n1 < 0 && RE[re + i + step] === 42) {
          n2 = bar(re + ni, re_len - ni, s + j, s_len - j, info, bi);
          if (n2 > 0) {
            nj = j + n2;
          }
        }

        if (RE[re + i + step] === 43 && nj === j) {
          return SLRE_NO_MATCH;
        }

        // If while loop body above was not executed for the * quantifier,
        // make sure the rest of the regex matches
        if (nj === j && ni < re_len && n2 < 0) {
          return SLRE_NO_MATCH;
        }

        // Returning here cause we've matched the rest of RE already
        return nj;
      }
      continue;
    }

    if (RE[re + i] === 91) { // '['
      n = match_set(re + i + 1, re_len - (i + 2), s + j, info);
      if (n <= 0) {
        return SLRE_NO_MATCH;
      }
      j += n;
    } else if (RE[re + i] === 40) { // '('
      n = SLRE_NO_MATCH;
      bi++;
      if (bi >= info.num_brackets) {
        return SLRE_INTERNAL_ERROR;
      }

      if (re_len - (i + step) <= 0) {
        // Nothing follows brackets
        n = doh(s + j, s_len - j, info, bi);
      } else {
        for (j2 = 0; j2 <= s_len - j; j2++) {
          n = doh(s + j, s_len - (j + j2), info, bi);
          if (n >= 0 && bar(re + i + step, re_len - (i + step), s + j + n, s_len - (j + n), info, bi) >= 0) {
            break;
          }
        }
      }

      if (n < 0) {
        return n;
      }
      if (info.caps !== null) {
        info.caps[bi - 1].ptr = s + j;
        info.caps[bi - 1].len = n;
      }
      j += n;
    } else if (RE[re + i] === 94) { // '^'
      if (j !== 0) {
        return SLRE_NO_MATCH;
      }
    } else if (RE[re + i] === 36) { // '$'
      if (j !== s_len) {
        return SLRE_NO_MATCH;
      }
    } else {
      if (j >= s_len) {
        return SLRE_NO_MATCH;
      }
      n = match_op(re + i, s + j, info);
      if (n <= 0) {
        return n;
      }
      j += n;
    }
  }

  return j;
}

// Process branch points
function doh(s, s_len, info, bi) {
  var b = info.brackets[bi];
  var i = 0;
  var len, result, p;

  do {
    p = i === 0 ? b.ptr : info.branches[b.branches + i - 1].schlong + 1;
    len = b.num_branches === 0 ? b.len
        : i === b.num_branches ? b.ptr + b.len - p
                               : info.branches[b.branches + i].schlong - p;
    result = bar(p, len, s, s_len, info, bi);
  } while (result <= 0 && i++ < b.num_branches); // At least 1 iteration

  return result;
}

function baz(s, s_len, info) {
  var result = -1;
  var is_anchored = RE[info.brackets[0].ptr] === 94;

  for (var i = 0; i <= s_len; i++) {
    result = doh(s + i, s_len - i, info, 0);
    if (result >= 0) {
      result += i;
      break;
    }
    if (is_anchored) {
      break;
    }
  }

  return result;
}

function setup_branch_points(info) {
  var i, j, tmp;

  // First, sort branches. Must be stable, no qsort. Use bubble algo.
  for (i = 0; i < info.num_branches; i++) {
    for (j = i + 1; j < info.num_branches; j++) {
      if (info.branches[i].bracket_index > info.branches[j].bracket_index) {
        tmp = info.branches[i];
        info.branches[i] = info.branches[j];
        info.branches[j] = tmp;
      }
    }
  }

  // For each bracket, set their branch points.
  for (i = j = 0; i < info.num_brackets; i++) {
    info.brackets[i].num_branches = 0;
    info.brackets[i].branches = j;
    while (j < info.num_branches && info.branches[j].bracket_index === i) {
      info.brackets[i].num_branches++;
      j++;
    }
  }
}

function foo(re, re_len, s, s_len, info) {
  var i, step;
  var depth = 0;

  // First bracket captures everything
  info.brackets[0].ptr = re;
  info.brackets[0].len = re_len;
  info.num_brackets = 1;

  // Make a single pass over regex string, memorize brackets and branches
  for (i = 0; i < re_len; i += step) {
    step = get_op_len(re + i, re_len - i);

    if (RE[re + i] === 124) { // '|'
      if (info.num_branches >= MAX_BRANCHES) {
        return SLRE_TOO_MANY_BRANCHES;
      }
      info.branches[info.num_branches].bracket_index =
        info.brackets[info.num_brackets - 1].len === -1 ? info.num_brackets - 1 : depth;
      info.branches[info.num_branches].schlong = re + i;
      info.num_branches++;
    } else if (RE[re + i] === 92) { // '\\'
      if (i >= re_len - 1) {
        return SLRE_INVALID_METACHARACTER;
      }
      if (RE[re + i + 1] === 120) {
        // Hex digit specification must follow
        if (i >= re_len - 3) {
          return SLRE_INVALID_METACHARACTER;
        }
        if (!(isxdigit(RE[re + i + 2]) && isxdigit(RE[re + i + 3]))) {
          return SLRE_INVALID_METACHARACTER;
        }
      } else {
        if (!is_metacharacter(RE[re + i + 1])) {
          return SLRE_INVALID_METACHARACTER;
        }
      }
    } else if (RE[re + i] === 40) { // '('
      if (info.num_brackets >= MAX_BRACKETS) {
        return SLRE_TOO_MANY_BRACKETS;
      }
      depth++; // Order is important here. Depth increments first.
      info.brackets[info.num_brackets].ptr = re + i + 1;
      info.brackets[info.num_brackets].len = -1;
      info.num_brackets++;
      if (info.num_caps > 0 && info.num_brackets - 1 > info.num_caps) {
        return SLRE_CAPS_ARRAY_TOO_SMALL;
      }
    } else if (RE[re + i] === 41) { // ')'
      var ind = info.brackets[info.num_brackets - 1].len === -1 ? info.num_brackets - 1 : depth;
      info.brackets[ind].len = re + i - info.brackets[ind].ptr;
      depth--;
      if (depth < 0) {
        return SLRE_UNBALANCED_BRACKETS;
      }
      if (i > 0 && RE[re + i - 1] === 40) {
        return SLRE_NO_MATCH;
      }
    }
  }

  if (depth !== 0) {
    return SLRE_UNBALANCED_BRACKETS;
  }
  setup_branch_points(info);

  return baz(s, s_len, info);
}

// struct regex_info is on the stack in slre.c: one object, reused
var regex_info = {
  brackets: [],
  num_brackets: 0,
  branches: [],
  num_branches: 0,
  caps: null,
  num_caps: 0,
  flags: 0
};
for (var i = 0; i < MAX_BRACKETS; i++) {
  regex_info.brackets[i] = { ptr: 0, len: 0, branches: 0, num_branches: 0 };
}
for (var i = 0; i < MAX_BRANCHES; i++) {
  regex_info.branches[i] = { bracket_index: 0, schlong: 0 };
}

function slre_match(regexp, s, s_len, caps, num_caps) {
  var info = regex_info;
  var re = 0;
  RE = regexp;
  S = s;

  // Initialize info structure
  info.flags = info.num_brackets = info.num_branches = 0;
  info.num_caps = num_caps;
  info.caps = caps;

  // Handle regexp flags. At the moment, only 'i' is supported
  if (memcmp(regexp, ignoreCasePrefix, 4) === 0) {
    info.flags |= IGNORE_CASE;
    re += 4;
  }

  return foo(re, strlen(RE, re), 0, s_len, info);
}

var text = cString("abbbababaabccababcacbcbcbabbabcbabcabcbbcbbac");
var regex1 = cString("(ab)+");
var regex2 = cString("(b.+)+");
var regex3 = cString("a[ab]*");
var regex4 = cString("([ab^c][ab^c])+");
var captures = [{ ptr: 0, len: 0 }];

function initialise_benchmark() {
}

function benchmark_body(lsf) {
  var ret = 0;

  for (var lsf_cnt = 0; lsf_cnt < lsf; lsf_cnt++) {
    var len = strlen(text, 0);
    ret = 0;

    ret += slre_match(regex1, text, len, captures, 1);
    ret += slre_match(regex2, text, len, captures, 1);
    ret += slre_match(regex3, text, len, captures, 1);
    ret += slre_match(regex4, text, len, captures, 1);
  }

  return ret;
}

function verify_benchmark(r) {
  return 102 === r;
}

function benchmark() {
  initialise_benchmark();
  var res = benchmark_body(SCALE_FACTOR);
  return verify_benchmark(res);
}

benchmark();
