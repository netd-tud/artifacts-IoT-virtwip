var SCALE_FACTOR = 1;
var ARCHIVE_FILES = 35;
var N_SEARCHES = 5;

// offsets of the fields of tar_header_t
var FILENAME = 0;
var SIZE = 124;
var IS_LINK = 156;
var SIZEOF_TAR_HEADER = 257;

// static, as in C
var header_buff = new Uint8Array(SIZEOF_TAR_HEADER * ARCHIVE_FILES);

var seed = 0;

function rand_beebs() {
  seed = (Math.imul(seed, 1103515245) + 12345) & ((1 << 31) - 1);
  return seed >>> 16;
}

function initialise_benchmark() {
  seed = 0;
}

function benchmark_body(lsf) {
  var found = 0;
  for (var k = 0; k < lsf; k++) {
    var hdr = header_buff;
    for (var i = 0; i < ARCHIVE_FILES; i++) {
      var c = i * SIZEOF_TAR_HEADER;
      for (var p = 0; p < SIZEOF_TAR_HEADER; p++) { // memset
        hdr[c + p] = 0;
      }
      var flen = 5 + (i % 94);
      hdr[c + IS_LINK] = 48; // '0'
      for (var p = 0; p < flen; p++) {
        hdr[c + FILENAME + p] = (rand_beebs() % 26) + 65;
      }
      hdr[c + SIZE] = 48; // '0'
    }

    found = 0;
    for (var p = 0; p < N_SEARCHES; p++) {
      var search = ((p + ((ARCHIVE_FILES / 2) | 0)) % ARCHIVE_FILES) * SIZEOF_TAR_HEADER + FILENAME;
      for (var i = 0; i < ARCHIVE_FILES; i++) {
        var c1 = i * SIZEOF_TAR_HEADER + FILENAME;
        var c2 = search;
        while (hdr[c1] !== 0 && hdr[c2] !== 0 && hdr[c1] === hdr[c2]) {
          c1++;
          c2++;
        }
        if (hdr[c1] === 0 && hdr[c2] === 0) {
          found++;
          break;
        }
      }
    }
  }
  return found === N_SEARCHES ? 1 : 0;
}

function verify_benchmark(r) {
  return r === 1;
}

function benchmark() {
  initialise_benchmark();
  var result = benchmark_body(SCALE_FACTOR);
  return verify_benchmark(result);
}

benchmark();
