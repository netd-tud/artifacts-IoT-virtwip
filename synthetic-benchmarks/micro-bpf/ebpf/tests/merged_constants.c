// Define static constant character arrays to ensure they are stored in the .rodata section
const int RET = 1;
const char *regexes[] = {"(ab)+", "(b.+)+", "a[ab]*", "([ab^c][ab^c])+"};

int benchmark(void) {
    char *str = "([ab^c][ab^c])+";
    for(int i = 0; i < sizeof(regexes[3]); i++) {
        if (regexes[3][i] != str[i]) {
            return -1;
        }
    }
    return RET;
}
