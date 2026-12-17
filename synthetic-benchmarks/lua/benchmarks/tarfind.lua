local SCALE_FACTOR = 1
local ARCHIVE_FILES = 35
local N_SEARCHES = 5

local seed = 0

local function rand_beebs()
    seed = (seed * 1103515245 + 12345) & ((1 << 31) - 1)
    return seed >> 16
end

-- uint8_t fields of tar_header_t: zero filled tables, isLink is a number
local function bytes(n)
    local field = {}
    for i = 1, n do
        field[i] = 0
    end
    return field
end

local function memset(field, value, n)
    for i = 1, n do
        field[i] = value
    end
end

-- static, as in C
local header_buff = {}
for i = 1, ARCHIVE_FILES do
    header_buff[i] = {
        filename = bytes(100),
        mode = bytes(8),
        uID = bytes(8),
        gID = bytes(8),
        size = bytes(12),
        mtime = bytes(12),
        checksum = bytes(8),
        isLink = 0,
        linkedFile = bytes(100)
    }
end

local function initialise_benchmark()
    seed = 0
end

local function benchmark_body(lsf)
    local found = 0
    for _ = 1, lsf do
        local hdr = header_buff
        for i = 1, ARCHIVE_FILES do
            local c = hdr[i]
            memset(c.filename, 0, 100)
            memset(c.mode, 0, 8)
            memset(c.uID, 0, 8)
            memset(c.gID, 0, 8)
            memset(c.size, 0, 12)
            memset(c.mtime, 0, 12)
            memset(c.checksum, 0, 8)
            c.isLink = 0
            memset(c.linkedFile, 0, 100)
            local flen = 5 + ((i - 1) % 94)
            c.isLink = 48 -- '0'
            for p = 1, flen do
                c.filename[p] = (rand_beebs() % 26) + 65
            end
            c.size[1] = 48 -- '0'
        end

        found = 0
        for p = 1, N_SEARCHES do
            local idx = ((p - 1 + ARCHIVE_FILES // 2) % ARCHIVE_FILES) + 1
            local search = hdr[idx].filename
            for i = 1, ARCHIVE_FILES do
                local filename = hdr[i].filename
                local c1, c2 = 1, 1
                while filename[c1] ~= 0 and search[c2] ~= 0 and filename[c1] == search[c2] do
                    c1 = c1 + 1
                    c2 = c2 + 1
                end
                if filename[c1] == 0 and search[c2] == 0 then
                    found = found + 1
                    break
                end
            end
        end
    end
    return (found == N_SEARCHES) and 1 or 0
end

local function verify_benchmark(r)
    return r == 1
end

local function benchmark()
    initialise_benchmark()
    local result = benchmark_body(SCALE_FACTOR)
    return verify_benchmark(result)
end

return benchmark()
