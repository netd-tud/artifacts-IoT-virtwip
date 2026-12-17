# import micropython

SCALE_FACTOR = 1
ARCHIVE_FILES = 35
N_SEARCHES = 5

# offsets of the fields of tar_header_t
FILENAME = 0
SIZE = 124
IS_LINK = 156
SIZEOF_TAR_HEADER = 257

# static, as in C
header_buff = bytearray(SIZEOF_TAR_HEADER * ARCHIVE_FILES)

seed = 0


def rand_beebs():
    global seed
    seed = (seed * 1103515245 + 12345) & ((1 << 31) - 1)
    return seed >> 16


def initialise_benchmark():
    global seed
    seed = 0


def benchmark_body(lsf):
    found = 0
    for k in range(lsf):
        hdr = header_buff
        for i in range(ARCHIVE_FILES):
            c = i * SIZEOF_TAR_HEADER
            for p in range(SIZEOF_TAR_HEADER):  # memset
                hdr[c + p] = 0
            flen = 5 + (i % 94)
            hdr[c + IS_LINK] = 48  # '0'
            for p in range(flen):
                hdr[c + FILENAME + p] = (rand_beebs() % 26) + 65
            hdr[c + SIZE] = 48  # '0'

        found = 0
        for p in range(N_SEARCHES):
            search = ((p + ARCHIVE_FILES // 2) % ARCHIVE_FILES) * SIZEOF_TAR_HEADER + FILENAME
            for i in range(ARCHIVE_FILES):
                c1 = i * SIZEOF_TAR_HEADER + FILENAME
                c2 = search
                while hdr[c1] != 0 and hdr[c2] != 0 and hdr[c1] == hdr[c2]:
                    c1 += 1
                    c2 += 1
                if hdr[c1] == 0 and hdr[c2] == 0:
                    found += 1
                    break

    return found == N_SEARCHES


def verify_benchmark(r):
    return r is True


def benchmark():
    initialise_benchmark()
    result = benchmark_body(SCALE_FACTOR)
    # print("")
    # micropython.mem_info()
    return verify_benchmark(result)
