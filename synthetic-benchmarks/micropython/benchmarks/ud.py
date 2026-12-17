# import micropython

SCALE_FACTOR = 1
a = [[0] * 20 for _ in range(20)]
b = [0] * 20
x = [0] * 20

chkerr = 0


def ludcmp(nmax: int, n: int):
    global a, b, x

    y = [0] * 100

    for i in range(n):
        for j in range(i + 1, n + 1):
            w = a[j][i]
            if i != 0:
                for k in range(i):
                    w -= a[j][k] * a[k][i]

            a[j][i] = w // a[i][i]

        for j in range(i + 1, n + 1):
            w = a[i + 1][j]
            for k in range(i + 1):
                w -= a[i + 1][k] * a[k][j]
            a[i + 1][j] = w

    y[0] = b[0]
    for i in range(1, n + 1):
        w = b[i]
        for j in range(i):
            w -= a[i][j] * y[j]
        y[i] = w

    x[n] = y[n] // a[n][n]
    for i in range(n - 1, -1, -1):
        w = y[i]
        for j in range(i + 1, n + 1):
            w -= a[i][j] * x[j]
        x[i] = w // a[i][i]

    return 0


def verify_benchmark(res: int):
    global x
    x_ref = [0, 0, 1, 1, 1, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]

    for i in range(20):
        if x[i] != x_ref[i]:
            return False
    return res == 0


def initialize_benchmark():
    pass


def benchmark_body():
    global a, b, chkerr, SCALE_FACTOR
    sf = SCALE_FACTOR

    for _ in range(sf):
        nmax = 20
        n = 5

        for i in range(n + 1):
            w = 0
            for j in range(n + 1):
                a[i][j] = (i + 1) + (j + 1)
                if i == j:
                    a[i][j] *= 2
                w += a[i][j]
            b[i] = w

        chkerr = ludcmp(nmax, n)

        # print("")
        # micropython.mem_info()
    return chkerr


def benchmark():
    initialize_benchmark()
    res = benchmark_body()
    return verify_benchmark(res)
