env_translation = {
    "jerryscript": "JerryScript",
    "micropython": "MicroPython",
    "lua": "Lua",
    "wamr": "WAMR",
    "wamr-fast": "WAMR (fast)",
    "micro-bpf": "µBPF",
    "femto-container": "Femto",
    "native": "Native"
}

benchmark_translation = {
    "matmult-int": "matmult",
    "nettle-sha256": "sha256"
}

rom_category_translation = {
    "Kernel": "Multi-Purpose OS",
    "Runtime": "Runtime",
    "Application": "Application"
}

ram_category_translation = {
    "Kernel": "Multi-Purpose OS",
    "Runtime": "Runtime",
    "Application": "Runtime",
    "Heap": "Heap",
    "Stack": "Stack"
}


def classify_rom_category(cat: str) -> str:
    return rom_category_translation.get(cat, "Other")

def classify_ram_category(cat: str) -> str:
    return ram_category_translation.get(cat, "Other")

def translate_our_names(s):
    return benchmark_translation.get(s, s)

b_order = ["mont64", "sha256", "md5", "crc_32", "ud", "xgboost", "tarfind", "huffbench", "statemate", "matmult", "nsichneu", "slre"]
b_cat = ["Pure Compute", "Mostly Compute", "Balanced", "Branching", "Memory", "Branching + Memory"]

metrics = ["Branching", "Memory", "Compute"]

embench_translation_dict = {
    "aha-mont64": "mont64",
    "crc32": "crc_32",
    "md5sum": "md5",
}

def translate_embench_names(s):
    return embench_translation_dict.get(s, s)

tud_benchmarks = set(["mont64", "crc_32", "huffbench", "matmult", "sha256", "nsichneu", "slre", "statemate", "ud", "md5", "tarfind", "xgboost"])
tum_benchmarks = set(["mont64", "crc_32", "depthconv", "edn", "huffbench", "matmult", "md5", "sha256", "qrduino", "statemate", "tarfind", "ud"])

tum_order = ["mont64", "sha256", "md5", "crc_32", "ud", "qrduino", "tarfind", "huffbench", "statemate", "matmult-int", "edn", "depthconv"]
