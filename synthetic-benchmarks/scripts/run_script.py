#!/usr/bin/env python3

# A benchmark is represented by the Benchmark class. This class contains
# information like the board, benchmark name (and path),
# and the default environment variables.
# The ExecutionStrategy list defines how the benchmark is exeucted.
# The BinarySearchExecutionStrategy executes a benchmark repreatedly
# while adjusting an environment variable to find a minimum.
# The IncrementalExecutionStrategy executes a benchmark repreatedly while
# adjusting one environment variable in fixed steps and records the runtime.
# The RegularExecutionStrategy just executes a benchmark
# and parses its output.
# The MeasuredLimitExecutionStrategy reads the minimum memory from a
# LOG_MEMORY run, searches the garbage collected heaps close above it and
# checks the result.


from config import Config
from update_config import with_margin, DEFAULT_MARGIN
import subprocess
from pathlib import Path
from typing import List, Dict, Tuple
import os
import time
import sys
import math
import csv
import datetime
import argparse
import serial


# Building takes most of the time per flash: build in parallel
MAKE_JOBS = f"-j{os.cpu_count() or 1}"


class FlashError(Exception):
    pass


class RunError(Exception):
    pass


class Benchmark:
    START_MARKER = "=== Benchmark Begins ==="
    END_MARKER = "=== Benchmark End ==="
    FAIL_MARKERS = [
        "error", "Error", "not enough memory", "exit 10:",
        "MemoryError", "Script execution error", "Exception",
        "failed", "false", "hardfault", "panic"
    ]
    # LOG_MEMORY=ON prints this header and one row before the END_MARKER
    MEMORY_HEADER = "stack;heap;riot_stack"

    def __init__(self, name: str, folder: str, environment: str, board: str,
                 scale_factor: int, iterations: int, env: Dict[str, str],
                 inter_line_timeout: int = 9, total_timeout: int = 180) -> None:
        self.name = name
        self.folder = folder
        self.environment = environment
        self.board = board
        self.scale_factor = scale_factor
        self.iterations = iterations
        self.env = env
        self.inter_line_timeout = inter_line_timeout
        self.total_timeout = total_timeout

    def __str__(self) -> str:
        return f"{self.name} for {self.environment}"

    def build_env(self, env_override: Dict[str, str] = None) -> Dict[str, str]:
        sys_env = os.environ.copy()
        command_env = {
            "BOARD": self.board,
            "BENCHMARK": self.name,
            "SCALE_FACTOR": str(self.scale_factor),
            "ITERATIONS": str(self.iterations),
            **self.env
        }
        command_env = sys_env | command_env
        if env_override:
            command_env.update(env_override)
        return command_env

    def flash(self, env_override: Dict[str, str] = None):
        command_env = self.build_env(env_override)
        sys.stdout.flush()
        flash_process = subprocess.run(
            ['make', MAKE_JOBS, 'all', 'flash'],
            cwd=self.folder,
            env=command_env, capture_output=True,
            text=True,
            bufsize=1,
            start_new_session=True,
        )
        if flash_process.returncode != 0:
            raise FlashError(
                f"Flashing failed with error {flash_process.returncode}!\n"
                f"STDOUT:\n{flash_process.stdout}\nSTDERR:\n{flash_process.stderr}"
            )

    def run(self, env_override: Dict[str, str] = None):
        output = ""
        success = True
        started = False

        # each benchmark waits at least 3 seconds before starting anyway.
        time.sleep(1)

        ser = serial.Serial('/dev/ttyACM0', baudrate=115200, timeout=0.01)
        ser.reset_input_buffer()  # Clear any stale data

        start = time.monotonic()
        end = start + self.total_timeout
        next_deadline = start + self.inter_line_timeout

        try:
            while True:
                t = time.monotonic()
                if t >= next_deadline or t >= end:
                    success = False
                    if started:
                        print("timed out - ", end="")
                    else:
                        print(f"no start marker after {self.inter_line_timeout} seconds -", end="")
                    break

                raw_line = ser.readline()
                if not raw_line:
                    continue

                line = raw_line.decode("utf-8", errors="replace")
                if self.START_MARKER in line:
                    started = True
                if not started:
                    continue
                # We only adjust the next_deadline if the benchmark already has started.
                # If not and it takes longer than inter_line_timeout seconds we fail.
                next_deadline = t + self.inter_line_timeout
                output += line

                if any(marker in line for marker in self.FAIL_MARKERS):
                    time.sleep(0.25)
                    while ser.in_waiting:
                        output += ser.readline().decode("utf-8", errors="replace")
                    success = False
                    break
                if self.END_MARKER in line:
                    break
        finally:
            ser.close()

        return (success, output)

    def parse_bench(self, stdout: str) -> List[Dict]:
        start_idx = stdout.index(self.START_MARKER) + len(self.START_MARKER)
        end_idx = stdout.index(self.END_MARKER)
        assert end_idx is not None and start_idx is not None, "The output passed to parse_bench is incomplete!"
        bench_output = stdout[start_idx:end_idx].strip()

        lines = []
        for line in bench_output.split("\n"):
            line = line.strip()
            if "# " in line:
                line = line.split("# ", 1)[1]
            # The LOG_MEMORY block (see parse_memory) follows the iteration rows
            if line == self.MEMORY_HEADER:
                break
            lines.append(line)

        header = lines[0].split(";")
        results = []
        for line in lines[1:]:
            if not line:
                continue
            values = line.split(";")
            row = {}
            for key, val in zip(header, values):
                row[key] = val
            results.append(row)
        return results

    def parse_memory(self, stdout: str) -> Dict[str, int] | None:
        """The LOG_MEMORY row as {"stack": .., "heap": .., "riot_stack": ..}.

        Empty fields (the variable does not apply) are left out. None if the
        output has no LOG_MEMORY block.
        """
        lines = [line.strip() for line in stdout.split("\n")]
        if self.MEMORY_HEADER not in lines:
            return None
        idx = lines.index(self.MEMORY_HEADER)
        if idx + 1 >= len(lines):
            return None
        keys = self.MEMORY_HEADER.split(";")
        values = lines[idx + 1].split(";")
        if len(values) != len(keys):
            return None
        return {k: int(v) for k, v in zip(keys, values) if v}

    def execute_strategies(self, execution_strategies: List['ExecutionStrategy']) -> List[Dict]:
        results = []
        base_info = {
            "benchmark": self.name,
            "board": self.board,
            "environment": self.environment,
            "scale_factor": self.scale_factor,
            "iterations": self.iterations,
        }
        for strategy in execution_strategies:
            strategy_results = strategy.execute(self)
            for i, res in enumerate(strategy_results):
                if i >= len(results):
                    # first result
                    results.append(base_info.copy())
                # add our value to the result
                results[i].update(res)
        return results


class NativeBenchmark(Benchmark):

    def flash(self, env_override: Dict[str, str] = None):
        command_env = self.build_env(env_override)
        sys.stdout.flush()
        flash_process = subprocess.run(
            ['make', MAKE_JOBS, 'all'],
            cwd=self.folder,
            env=command_env, capture_output=True,
            text=True,
            bufsize=1,
            start_new_session=True,
        )
        if flash_process.returncode != 0:
            raise FlashError(
                f"Flashing failed with error {flash_process.returncode}!\n"
                f"STDOUT:\n{flash_process.stdout}\nSTDERR:\n{flash_process.stderr}"
            )


    def run(self, env_override: Dict[str, str] = None):
        output = ""
        success = False  # Only succeeds if we explicitly see the END_MARKER.

        # each benchmark waits at least 3 seconds before starting anyway.
        time.sleep(1)

        binary_path = f"{self.folder}/bin/native64/{self.environment.removesuffix("-fast")}_benchmark.elf"

        env = os.environ.copy()
        if env_override:
            env.update(env_override)

        proc = subprocess.Popen(
            [binary_path],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            env=env,
            text=True,
            errors="replace",
            bufsize=1,  # line-buffered
        )

        deadline = time.monotonic() + 30.0

        try:
            while True:
                # Fail if we run past the 30 second total timeout.
                if time.monotonic() >= deadline:
                    print("timed out - ", end="")
                    success = False
                    break

                line = proc.stdout.readline()
                if not line:
                    # EOF: the process closed stdout and we've drained it all.
                    if self.END_MARKER not in output:
                        print("process exited before end marker - ", end="")
                        success = False
                    break

                output += line

                # Fail immediately if any fail marker shows up.
                if any(marker in line for marker in self.FAIL_MARKERS):
                    print("fail marker detected - ", end="")
                    success = False
                    break

                # Success: the end marker was written.
                if self.END_MARKER in line:
                    success = True
                    break
        finally:
            if proc.poll() is None:
                proc.kill()
            proc.wait()
            if proc.stdout:
                proc.stdout.close()

        return (success, output)


def parse_config(config_file: str) -> 'Config':
    return Config.from_yml(config_file)


class ExecutionStrategy:

    def execute(self, benchmark: 'Benchmark') -> List[Dict]:
        pass


class RegularExecutionStrategy(ExecutionStrategy):
    def __init__(self) -> None:
        pass

    def execute(self, benchmark: 'Benchmark') -> List[Dict]:
        results = []

        print(f'Flashing {benchmark} - ', end="")
        sys.stdout.flush()
        benchmark.flash({})
        print('done - ', end="")
        sys.stdout.flush()

        success, stdout = benchmark.run({})
        if success:
            print("Parsed!")
            result = self.parse_output(benchmark, stdout)
            results.extend(result)
        else:
            raise RuntimeError(f"Failure while executing {benchmark}. ENV: {benchmark.build_env()}. STDOUT: {stdout}")
        return results

    def parse_output(self, benchmark: 'Benchmark', stdout: str) -> List[Dict]:
        # we decode with `errrors=replace` -> we check for the replacement
        # symbol to determine if we encountered decoding errors.
        if chr(0xfffd) in stdout:
            raise RuntimeError(f"{benchmark} encountered errors while decoding")
        return benchmark.parse_bench(stdout)


class IncrementalExecutionStrategy(ExecutionStrategy):
    def __init__(self, target_vari: str, start: int, step: int) -> None:
        self.target_vari = target_vari
        self.start = start
        self.step = step

    def execute(self, benchmark: 'Benchmark') -> List[Dict]:
        results = []
        current = self.start

        while current > 0:
            env_override = {
                self.target_vari: str(current),
            }

            print(f'Flashing {benchmark}({self.target_vari}={current}) - ', end="")
            sys.stdout.flush()
            benchmark.flash(env_override)
            print('done - ', end="")
            sys.stdout.flush()

            success, stdout = benchmark.run(env_override)
            if success:
                print(f"{self.target_vari}={current} runs")
                result = benchmark.parse_bench(stdout)
                for r in result:
                    # The benchmark does not print is heap or stack, so we add it to the result
                    r[self.target_vari.lower()] = current
                results.extend(result)
            else:
                print(f"{self.target_vari}={current} fails")
                print(f"STDOUT:\n{stdout.replace('\n', '\n\t')}")
                break
            sys.stdout.flush()
            current -= self.step

        sys.stdout.flush()
        if len(results) == 0:
            print(f"{benchmark} did not run for {self.target_vari}={current}")
        return results


class BinarySearchExecutionStrategy(ExecutionStrategy):
    def __init__(self, target_vari: str, start: int, end: int, precision: int) -> None:
        assert start < end
        self.target_vari = target_vari
        self.start = start
        self.end = end
        self.precision = precision

    def execute(self, benchmark: 'Benchmark') -> List[Dict]:
        low = self.start
        high = self.end
        last_successful_value = None

        while (high - low) >= self.precision and high > 1:
            mid = (low + high) // 2
            assert mid > 0

            env_override = {
                'ITERATIONS': '2',
                self.target_vari: str(mid),
            }

            print(f'Flashing {benchmark}({self.target_vari}={mid}) - ', end="")
            sys.stdout.flush()
            benchmark.flash(env_override)
            print('done - ', end="")
            sys.stdout.flush()

            success, stdout = benchmark.run(env_override)
            if success:
                print(f"{self.target_vari}={mid} runs")
                last_successful_value = mid
                high = mid
            else:
                print(f"{self.target_vari}={mid} fails")
                # print(f"ENV: {benchmark.build_env(env_override)}")
                # print(f"STDOUT:\n{stdout.replace('\n', '\n\t')}")
                low = mid + self.precision
            sys.stdout.flush()

        value = last_successful_value
        print(f"=== {benchmark} {self.target_vari}={value} ===")
        return [{self.target_vari.lower(): value}]


class MeasuredLimitExecutionStrategy(ExecutionStrategy):
    """Minimum STACK, HEAP and RIOT_STACK from one LOG_MEMORY run.

    1. measure: LOG_MEMORY=ON (DEVELHELP=1) with the generous config values.
       STACK and RIOT_STACK are taken as measured.
    2. search (garbage collected HEAP only): the measured heap is a lower
       bound (allocator overhead, fragmentation), so binary search the real
       minimum between it and `heap_factor` times it in the normal build.
    3. check: one run of the normal build with the values stage 2 will use
       (all minimums together, plus update_config.py's margin) and the
       benchmark's full iterations. The result is still the minimums:
       update_config.py adds the margin. If a searched HEAP fails there,
       the check retries with HEAP at CHECK_HEAP_FACTORS times the minimum;
       the reported HEAP is then raised so the margin yields the value that
       passed.

    Only variables in the benchmark's env are reported. If a step fails, the
    benchmark gets no values (update_config.py then keeps the config values)
    and it is listed in `failures`.
    """

    # Constant garbage collection makes measurement runs much slower
    # (micropython crc_32: ~5 minutes per iteration). Crashes print a fail
    # marker right away, so only a hang waits this long.
    MEASURE_INTER_LINE_TIMEOUT = 3600
    MEASURE_TOTAL_TIMEOUT = 7200

    # Check run heap factors (relative to the searched minimum) tried after
    # the margin, for garbage collected heaps only
    CHECK_HEAP_FACTORS = (1.2, 1.3)

    failures: List[str] = []

    def __init__(self, search_heap: bool, check_iterations: int,
                 heap_factor: float = 1.35, heap_precision: int = 100,
                 margin: float = DEFAULT_MARGIN) -> None:
        self.search_heap = search_heap
        self.check_iterations = check_iterations
        self.margin = margin
        self.heap_factor = heap_factor
        self.heap_precision = heap_precision

    def _try(self, benchmark: 'Benchmark', env_override: Dict[str, str],
             what: str, measure: bool = False) -> Tuple[bool, str]:
        print(f'Flashing {benchmark} ({what}) - ', end="")
        sys.stdout.flush()
        benchmark.flash(env_override)
        print('done - ', end="")
        sys.stdout.flush()
        timeouts = (benchmark.inter_line_timeout, benchmark.total_timeout)
        if measure:
            benchmark.inter_line_timeout = self.MEASURE_INTER_LINE_TIMEOUT
            benchmark.total_timeout = self.MEASURE_TOTAL_TIMEOUT
        try:
            success, stdout = benchmark.run(env_override)
        finally:
            benchmark.inter_line_timeout, benchmark.total_timeout = timeouts
        print("runs" if success else "fails")
        sys.stdout.flush()
        return success, stdout

    def _fail(self, benchmark: 'Benchmark', reason: str, stdout: str = "") -> List[Dict]:
        print(f"=== {benchmark} FAILED: {reason} ===")
        if stdout:
            print(f"STDOUT:\n\t{stdout.strip().replace('\n', '\n\t')}")
        self.failures.append(f"{benchmark}: {reason}")
        return [{}]

    def _search_heap(self, benchmark: 'Benchmark', measured: int) -> int | None:
        """Smallest HEAP (within heap_precision) the normal build runs with."""
        precision = 1 if measured < 500 else self.heap_precision  # jerryscript: KiB
        configured = int(benchmark.env["HEAP"])
        low = measured - 1  # treated as failing: the measurement is a lower bound
        high = max(math.ceil(measured * self.heap_factor), measured + precision)

        def runs(heap: int) -> bool:
            env = {"ITERATIONS": "2", "HEAP": str(heap)}
            return self._try(benchmark, env, f"HEAP={heap}")[0]

        if not runs(high):
            print(f"{benchmark}: HEAP={high} ({self.heap_factor}x measured) fails,"
                  f" widening up to the configured {configured}")
            if high >= configured or not runs(configured):
                return None
            low, high = high, configured

        while high - low > precision:
            mid = (low + high) // 2
            if runs(mid):
                high = mid
            else:
                low = mid
        return high

    def execute(self, benchmark: 'Benchmark') -> List[Dict]:
        variables = [v for v in ("STACK", "HEAP", "RIOT_STACK") if v in benchmark.env]

        # 1. measure
        # With constant garbage collection the heap peak does not depend on
        # the iterations: one is enough (the check runs all of them)
        measure_env = {"ITERATIONS": "1" if self.search_heap else "2",
                       "LOG_MEMORY": "ON", "DEVELHELP": "1"}
        try:
            success, stdout = self._try(benchmark, measure_env, "LOG_MEMORY", measure=True)
        except FlashError as e:
            return self._fail(benchmark, "measurement build/flash failed", str(e))
        if not success:
            return self._fail(benchmark, "measurement run failed", stdout)
        memory = benchmark.parse_memory(stdout)
        if memory is None:
            return self._fail(benchmark, "no LOG_MEMORY row in the output", stdout)
        missing = [v for v in variables if v.lower() not in memory]
        if missing:
            return self._fail(benchmark, f"LOG_MEMORY has no value for {missing}", stdout)
        values = {v: memory[v.lower()] for v in variables}
        print(f"{benchmark} measured: {values}")

        # 2. search the garbage collected heap
        if self.search_heap and "HEAP" in values:
            try:
                heap = self._search_heap(benchmark, values["HEAP"])
            except FlashError as e:
                return self._fail(benchmark, "heap search build/flash failed", str(e))
            if heap is None:
                return self._fail(benchmark, "no HEAP up to the configured value runs")
            print(f"{benchmark} HEAP: measured {values['HEAP']}, runs with {heap}"
                  f" ({heap / values['HEAP']:.2f}x)")
            values["HEAP"] = heap

        # 3. check the values stage 2 will use, all together. A garbage
        # collected heap that runs at its minimum can still fail with a bit
        # more (micropython tarfind: 8595 runs, 9455 fails): the GC does not
        # compact, and the heap size moves where objects land. Then retry
        # with larger heaps and report the minimum update_config.py turns
        # into the heap that passed.
        environment = Path(benchmark.folder).name
        minimums = dict(values)
        heap_factors = [self.margin]
        if self.search_heap and "HEAP" in values:
            heap_factors += [f for f in self.CHECK_HEAP_FACTORS if f > self.margin]
        for i, factor in enumerate(heap_factors):
            if "HEAP" in minimums:
                values["HEAP"] = math.ceil(minimums["HEAP"] * factor / self.margin)
            final = {v: with_margin(environment, v, n, self.margin) for v, n in values.items()}
            check_env = {"ITERATIONS": str(self.check_iterations),
                         **{v: str(n) for v, n in final.items()}}
            try:
                success, stdout = self._try(benchmark, check_env, f"check {final}")
            except FlashError as e:
                return self._fail(benchmark, "check build/flash failed", str(e))
            if success:
                break
            if i + 1 < len(heap_factors):
                print(f"{benchmark}: check with {final} failed, retrying with HEAP"
                      f" {heap_factors[i + 1]}x the minimum {minimums['HEAP']}")
        if not success:
            tried = ", ".join(f"{f}x" for f in heap_factors)
            return self._fail(benchmark, f"check run with {final} (minimums {minimums},"
                              f" heap factors tried: {tried}) failed", stdout)
        if benchmark.parse_memory(stdout) is not None:
            return self._fail(benchmark, "check build still has LOG_MEMORY (stale build?)", stdout)
        if values != minimums:
            print(f"{benchmark}: check passed with HEAP {final['HEAP']}"
                  f" ({final['HEAP'] / minimums['HEAP']:.2f}x the minimum {minimums['HEAP']});"
                  f" reporting HEAP={values['HEAP']} so the margin gives that value")

        for v, n in values.items():
            print(f"=== {benchmark} {v}={n} ===")
        return [{v.lower(): n for v, n in values.items()}]


def gen_gc_pressure_benchmarks(config: 'Config') -> List[Tuple[Benchmark, List['ExecutionStrategy']]]:
    ben_exec_pairs = []
    projected_time = 0
    number_flashes = 0
    margin = 2.0
    for bench in config.benchmarks:
        print(f"Generating execution strategies for {bench.name} on a {bench.board_name}"
              " testing garbage collector pressure.")
        for se in bench.supported_environments:
            if se.get("name") not in ["jerryscript", "micropython", "lua"]:
                continue
            env = se.get("env", {})
            target_env = {**{k: str(v) for k, v in env.items()}}
            reduced_iterations = 8

            benchmark = Benchmark(
                name=bench.name,
                folder=str(Path(se.get("name"))),
                board="nrf52840dk",
                scale_factor=int(bench.scale_factor),
                iterations=reduced_iterations,
                environment=se.get("label", se.get("name")),
                env=target_env,
            )

            strategies = []

            if "HEAP" in env:
                step = 1 if se.get("name") == "jerryscript" else 1000
                max_heap = 180 if se.get("name") == "jerryscript" else 180_000
                # The heap value already has a 10% margin increase it to 100%
                start = min(int(target_env["HEAP"]) / 1.1 * margin, max_heap)
                projected_n = math.ceil((start - start / margin)/step)
                # 30 seconds flashing + 16 seconds reading times the number of steps
                projected_time += projected_n * (30 + 16)
                number_flashes += projected_n
                strategies.append(IncrementalExecutionStrategy("HEAP", math.ceil(start), step))

            ben_exec_pairs.append((benchmark, strategies))

    print(f"Projected runtime: {datetime.timedelta(seconds=projected_time)} ({number_flashes} flashes)")
    return ben_exec_pairs


def gen_limit_benchmarks(config: 'Config') -> List[Tuple[Benchmark, List['ExecutionStrategy']]]:
    ben_exec_pairs = []
    projected_time = 0
    number_flashes = 0
    for bench in config.benchmarks:
        print(f"Generating execution strategies for {bench.name} on a {bench.board_name}"
              " testing the limits for HEAP, STACK, and RIOT_STACK.")
        for se in bench.supported_environments:
            env = se.get("env", {})
            target_env = {**{k: str(v) for k, v in env.items()}}

            benchmark = Benchmark(
                name=bench.name,
                folder=str(Path(se.get("name"))),
                board="nrf52840dk",
                scale_factor=int(bench.scale_factor),
                iterations=2,
                environment=se.get("label", se.get("name")),
                env=target_env,
            )

            strategies = []

            for target_vari in ["HEAP", "STACK"]:
                if target_vari not in env:
                    continue
                end = int(target_env[target_vari])
                # jerryscript uses kB instead of bytes -> give it an additional margin
                if end < 500:
                    end += 3
                precision = 1 if end < 500 else 100
                strategies.append(BinarySearchExecutionStrategy(target_vari, 0, end, precision))
                # (30 seconds compiling and flashing + 16 seconds reading) * complexity of our search
                projected_time += (30 + 16) * math.ceil(math.log(end // precision))
                number_flashes += math.ceil(math.log2(end // precision))

            if "RIOT_STACK" in env:
                end = int(target_env["RIOT_STACK"])
                strategies.append(BinarySearchExecutionStrategy("RIOT_STACK", 0, end, 100))
                # (30 seconds compiling and flashing + 16 seconds reading) * complexity of our search
                projected_time += (30 + 16) * math.ceil(math.log(end // 100))
                number_flashes += math.ceil(math.log2(end // 100))

            ben_exec_pairs.append((benchmark, strategies))

    print(f"Projected runtime: {datetime.timedelta(seconds=projected_time)} ({number_flashes} flashes)")
    return ben_exec_pairs


def gen_measured_limit_benchmarks(config: 'Config') -> List[Tuple[Benchmark, List['ExecutionStrategy']]]:
    ben_exec_pairs = []
    number_flashes = 0
    for bench in config.benchmarks:
        print(f"Generating execution strategies for {bench.name} on a {bench.board_name}"
              " measuring the limits for HEAP, STACK, and RIOT_STACK with LOG_MEMORY.")
        for se in bench.supported_environments:
            env = se.get("env", {})
            target_env = {k: str(v) for k, v in env.items()}

            benchmark = Benchmark(
                name=bench.name,
                folder=str(Path(se.get("name"))),
                board="nrf52840dk",
                scale_factor=int(bench.scale_factor),
                iterations=2,
                environment=se.get("label", se.get("name")),
                env=target_env,
            )

            search_heap = se.get("name") in ["jerryscript", "micropython", "lua"] and "HEAP" in env
            strategy = MeasuredLimitExecutionStrategy(search_heap, int(bench.iterations))
            # measure + check, and for the heap search about log2(0.35 * heap / precision) + 1
            number_flashes += 2
            if search_heap:
                heap = int(env["HEAP"]) / 2  # the measured heap is not known yet
                precision = 1 if heap < 500 else strategy.heap_precision
                number_flashes += 1 + math.ceil(math.log2(max(2, 0.35 * heap / precision)))
            ben_exec_pairs.append((benchmark, [strategy]))

    # 30 seconds compiling and flashing + 16 seconds reading
    print(f"Projected runtime: {datetime.timedelta(seconds=number_flashes * (30 + 16))}"
          f" ({number_flashes} flashes, estimated)")
    return ben_exec_pairs


def gen_runtime_benchmarks(config: 'Config') -> List[Tuple[Benchmark, List['ExecutionStrategy']]]:
    ben_exec_pairs = []
    number_flashes = 0
    for bench in config.benchmarks:
        print(f"Generating execution strategies for {bench.name} on a {bench.board_name}"
              " tracking their runtime.")
        for se in bench.supported_environments:
            env = se.get("env", {})
            env["DEVELHELP"] = "0"
            target_env = {
                **{k: str(v) for k, v in env.items()}
            }
            benchmark = Benchmark(
                name=bench.name,
                folder=str(Path(se.get("name"))),
                board="nrf52840dk",
                scale_factor=int(bench.scale_factor),
                iterations=int(bench.iterations),
                environment=se.get("label", se.get("name")),
                env=target_env,
            )
            strategies = [RegularExecutionStrategy()]
            ben_exec_pairs.append((benchmark, strategies))
    number_flashes = len(ben_exec_pairs)
    print(f"Projected runtime: {datetime.timedelta(seconds=number_flashes * 40)} ({number_flashes} flashes)")
    return ben_exec_pairs


def gen_native_runtime_benchmarks(config: 'Config') -> List[Tuple[Benchmark, List['ExecutionStrategy']]]:
    ben_exec_pairs = []
    number_flashes = 0
    for bench in config.benchmarks:
        print(f"Generating execution strategies for {bench.name} on a {bench.board_name}"
              " tracking their runtime.")
        for se in bench.supported_environments:
            env = se.get("env", {})
            target_env = {
                **{k: str(v) for k, v in env.items()}
            }
            benchmark = NativeBenchmark(
                name=bench.name,
                folder=str(Path(se.get("name"))),
                board="native",
                scale_factor=int(bench.scale_factor),
                iterations=int(bench.iterations),
                environment=se.get("label", se.get("name")),
                env=target_env,
            )
            strategies = [RegularExecutionStrategy()]
            ben_exec_pairs.append((benchmark, strategies))
    number_flashes = len(ben_exec_pairs)
    print(f"Projected runtime: {datetime.timedelta(seconds=number_flashes * 40)} ({number_flashes} flashes)")
    return ben_exec_pairs


def gen_allocations_benchmarks(config: 'Config') -> List[Tuple[Benchmark, List['ExecutionStrategy']]]:
    ben_exec_pairs = []
    for bench in config.benchmarks:
        print(f"Generating execution strategies for {bench.name} on a {bench.board_name}"
              " tracking their dynamic memory allocations.")
        for se in bench.supported_environments:
            env = se.get("env", {""})
            if se.get("name") not in ["micro-bpf", "wamr", "femto-container"]:
                continue
            target_env = {
                "LOG_RUNTIME": "OFF",
                "LOG_MALLOC": "ON",
                **{k: str(v) for k, v in env.items()}
            }
            target_env["RIOT_STACK"] = str(int(target_env["RIOT_STACK"]) + 2048)
            benchmark = Benchmark(
                name=bench.name,
                folder=str(Path(se.get("name"))),
                board="nrf52840dk",
                scale_factor=int(bench.scale_factor),
                iterations=int(bench.iterations),
                environment=se.get("label", se.get("name")),
                env=target_env,
            )
            strategies = [RegularExecutionStrategy()]
            ben_exec_pairs.append((benchmark, strategies))
    number_flashes = len(ben_exec_pairs)
    print(f"Projected runtime: {datetime.timedelta(seconds=number_flashes * 40)} ({number_flashes} flashes)")
    return ben_exec_pairs


def gen_load_breakdown_benchmarks(config: 'Config') -> List[Tuple[Benchmark, List[ExecutionStrategy]]]:
    ben_exec_pairs = []
    number_flashes = 0
    for bench in config.benchmarks:
        print(f"Generating execution strategies for {bench.name} on a {bench.board_name}"
              " logging their internals.")
        for se in bench.supported_environments:
            env = se.get("env", {})
            if se.get("name") not in ["lua", "micropython", "jerryscript", "wamr", "wamr-fast"]:
                continue
            target_env = {
                "LOG_RUNTIME": "OFF",
                "LOG_INTERNALS": "ON",
                **{k: str(v) for k, v in env.items()}
            }
            # giving it some buffer for the additional data structures
            target_env["RIOT_STACK"] = str(int(target_env["RIOT_STACK"]) + 1024)
            benchmark = Benchmark(
                name=bench.name,
                folder=str(Path(se.get("name"))),
                board="nrf52840dk",
                scale_factor=int(bench.scale_factor),
                iterations=1,
                environment=se.get("label", se.get("name")),
                env=target_env,
            )
            strategies = [RegularExecutionStrategy()]
            ben_exec_pairs.append((benchmark, strategies))
    number_flashes = len(ben_exec_pairs)
    print(f"Projected runtime: {datetime.timedelta(seconds=number_flashes * 40)} ({number_flashes} flashes)")
    return ben_exec_pairs


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("command", choices=["gc_pressure", "limit", "measure", "runtime", "runtime_native", "alloc", "load"])
    parser.add_argument("--config", required=True)
    parser.add_argument("--output", required=True)
    args = parser.parse_args()

    config = parse_config(args.config)
    match args.command:
        case "gc_pressure":
            ben_exec_pairs = gen_gc_pressure_benchmarks(config)
        case "limit":
            ben_exec_pairs = gen_limit_benchmarks(config)
        case "measure":
            ben_exec_pairs = gen_measured_limit_benchmarks(config)
        case "runtime":
            ben_exec_pairs = gen_runtime_benchmarks(config)
        case "runtime_native":
            ben_exec_pairs = gen_native_runtime_benchmarks(config)
        case "alloc":
            ben_exec_pairs = gen_allocations_benchmarks(config)
        case "load":
            ben_exec_pairs = gen_load_breakdown_benchmarks(config)
        case _:
            raise RuntimeError(f"Unknown command {args.command}!")

    output = []
    for benchmark, exec_strats in ben_exec_pairs:
        output.extend(benchmark.execute_strategies(exec_strats))

    keys = list(dict.fromkeys(k for o in output for k in o.keys()).keys())
    with open(args.output, "w", newline="") as output_file:
        writer = csv.DictWriter(output_file, fieldnames=keys)
        writer.writeheader()
        writer.writerows(output)
    print(f"Wrote output to {args.output}")
    if MeasuredLimitExecutionStrategy.failures:
        print(f"{len(MeasuredLimitExecutionStrategy.failures)} benchmark(s) failed"
              " and keep their config values:")
        for f in MeasuredLimitExecutionStrategy.failures:
            print(f"\t{f}")


if __name__ == "__main__":
    main()
