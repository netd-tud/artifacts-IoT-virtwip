#!/usr/bin/env python3

import argparse
import os
import signal
import subprocess
import sys
from pathlib import Path

import yaml

from textual.app import App, ComposeResult
from textual.containers import Horizontal, Vertical
from textual.widgets import Button, Input, Label, Select, Static

ROOT = Path(__file__).resolve().parent
CONFIG_DEFAULT = ROOT / "configs" / "nrf-config-limited.yaml"

ENV_FOLDERS = {
    "lua": "lua",
    "micropython": "micropython",
    "jerryscript": "jerryscript",
    "wamr": "wamr",
    "wamr-fast": "wamr",
    "femto-container": "femto-container",
    "micro-bpf": "micro-bpf",
    "uvm32": "uvm32",
    "native": "native",
}

OPTION_ORDER = [
    "BOARD",
    "RIOT_STACK",
    "STACK",
    "HEAP",
    "SCALE_FACTOR",
    "ITERATIONS",
    "LOG_RUNTIME",
    "LOG_INTERNALS",
    "LOG_MALLOC",
]

BOARD_OPTIONS = [("native", "native"), ("nrf52840dk", "nrf52840dk")]

EDITABLE_KEYS = {"BOARD", "RIOT_STACK", "STACK", "HEAP", "SCALE_FACTOR", "ITERATIONS"}

LOG_KEYS = ("LOG_RUNTIME", "LOG_INTERNALS", "LOG_MALLOC")
LOG_OPTIONS = [(k, k) for k in LOG_KEYS] + [("None", "")]
LOG_ID = "input-LOG"


def load_yaml(path):
    with open(path) as f:
        return yaml.safe_load(f)


def find_env_defaults(config_data, env, benchmark):
    for bench in config_data["benchmarks"]:
        if bench["name"] != benchmark:
            continue
        for board in bench.get("boards", []):
            board_name = board["board_name"]
            for se in board.get("supported_environments", []):
                name = se.get("name")
                label = se.get("label")
                if env == "wamr-fast":
                    if name == "wamr" and label == "wamr-fast":
                        return board_name, bench, se
                elif name == env and not label:
                    return board_name, bench, se
    raise KeyError(f"no defaults for {env} / {benchmark}")


def build_defaults(board_name, bench, se):
    env = se.get("env", {})
    defaults = {
        "BOARD": board_name,
        "RIOT_STACK": str(env.get("RIOT_STACK", 4096)),
        "SCALE_FACTOR": str(bench["scale_factor"]),
        "ITERATIONS": "1",
        "LOG_RUNTIME": "ON",
        "LOG_INTERNALS": "OFF",
        "LOG_MALLOC": "OFF",
    }
    for opt in ("STACK", "HEAP"):
        if opt in env:
            defaults[opt] = str(env[opt])

    readonly = {k: str(v) for k, v in env.items() if k not in defaults}

    return defaults, readonly


def config_file_path(env, benchmark):
    folder = ROOT / ENV_FOLDERS[env]
    if env == "wamr-fast":
        return folder / ".run_single" / "fast" / f"{benchmark}.yaml"
    return folder / ".run_single" / f"{benchmark}.yaml"


def load_saved_config(path):
    if not path.exists():
        return None
    data = load_yaml(path)
    return data.get("options", {})


def save_config(path, options):
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "w") as f:
        yaml.safe_dump({"options": options}, f, sort_keys=False)


class RunSingleApp(App):
    CSS = """
    Screen { align: center top; }
    #title { text-align: center; padding: 0 0 1 0; }
    .sized-row { height: auto; }
    .sized-row Vertical { height: auto; width: 1fr; }
    Input { margin: 0 0 1 0; }
    Select { margin: 0 0 1 0; }
    Label { padding: 0; margin: 0; }
    .readonly { color: gray; }
    Button { margin: 1 1 0 0; }
    """

    def __init__(self, env, benchmark, folder, options, defaults, saved, readonly, cfg_path):
        super().__init__(ansi_color=True)
        self.env = env
        self.benchmark = benchmark
        self.folder = folder
        self.options = options
        self.defaults = defaults
        self.saved = saved
        self.readonly = readonly
        self.cfg_path = cfg_path

    def _initial_values(self):
        if self.saved:
            return {**self.defaults, **self.saved}
        return dict(self.defaults)

    def _log_selection(self, values):
        for k in LOG_KEYS:
            if values.get(k) == "ON":
                return k
        return ""

    def compose(self) -> ComposeResult:
        yield Static(f"{self.env} / {self.benchmark}", id="title")
        values = self._initial_values()
        sizes = [v for v in self.options if v in ["RIOT_STACK", "STACK", "HEAP"]]
        yield Label("BOARD")
        yield Select(BOARD_OPTIONS, value=values["BOARD"], id=f"input-BOARD")
        with Horizontal(classes="sized-row"):
            for s in sizes:
                with Vertical():
                    yield Label(s)
                    yield Input(value=str(values[s]), id=f"input-{s}")
        with Horizontal(classes="sized-row"):
            for v in ["SCALE_FACTOR", "ITERATIONS"]:
                with Vertical():
                    yield Label(v)
                    yield Input(value=str(values[v]), id=f"input-{v}")
        if any(o in LOG_KEYS for o in self.options):
            yield Label("LOG")
            yield Select(LOG_OPTIONS, value=self._log_selection(values), id=LOG_ID)
        for k, v in self.readonly.items():
            yield Label(f"{k}: {v}", classes="readonly")
        with Horizontal():
            yield Button("Term", id="term", variant="primary")
            yield Button("Debug", id="debug")
            yield Button("Cosy", id="cosy")
            yield Button("Reset", id="reset")

    def on_mount(self):
        self.query_one("#term", Button).focus()

    def get_values(self):
        values = {}
        for opt in self.options:
            if opt == "BOARD":
                values[opt] = self.query_one(f"#input-{opt}", Select).value
            elif opt in LOG_KEYS:
                continue
            else:
                values[opt] = self.query_one(f"#input-{opt}", Input).value
        if any(o in LOG_KEYS for o in self.options):
            selection = self.query_one(f"#{LOG_ID}", Select).value
            for k in LOG_KEYS:
                values[k] = "ON" if k == selection else "OFF"
        return values

    def set_values(self, values):
        for opt in self.options:
            if opt == "BOARD":
                self.query_one(f"#input-{opt}", Select).value = values.get(opt, "nrf52840dk")
            elif opt in LOG_KEYS:
                continue
            else:
                self.query_one(f"#input-{opt}", Input).value = str(values.get(opt, ""))
        if any(o in LOG_KEYS for o in self.options):
            self.query_one(f"#{LOG_ID}", Select).value = self._log_selection(values)

    def on_button_pressed(self, event: Button.Pressed):
        if event.button.id == "reset":
            self.set_values(self.defaults)
        elif event.button.id in ["term", "debug", "cosy"]:
            values = self.get_values()
            save_config(self.cfg_path, values)
            env_vars = {
                "BENCHMARK": self.benchmark,
                **values,
                **self.readonly,
            }
            self.exit((env_vars, str(event.button.id)))


def render_completion(script_path):
    config_data = load_yaml(CONFIG_DEFAULT)
    benchmarks = [b["name"] for b in config_data["benchmarks"]]
    envs = list(ENV_FOLDERS.keys())
    envs_re = "|".join(envs)
    script_name = Path(script_path).name
    return (
        f"#compdef run_single {script_name} ./{script_name} {script_path}\n"
        "\n"
        "_run_single() {\n"
        "    local -a envs\n"
        f"    envs=({' '.join(envs)})\n"
        "    local -a benches\n"
        f"    benches=({' '.join(benchmarks)})\n"
        "\n"
        "    if (( CURRENT == 2 )); then\n"
        "        local -a cmds\n"
        "        cmds=(run install-completion)\n"
        "        _alternative \\\n"
        "            'commands:command:(run install-completion)' \\\n"
        "            \"environments:environment:($envs)\"\n"
        "        return\n"
        "    fi\n"
        "\n"
        "    case ${words[2]} in\n"
        "        install-completion)\n"
        "            _arguments '--dest[Destination directory]:dir:_files -/'\n"
        "            ;;\n"
        "        run)\n"
        "            if (( CURRENT == 3 )); then\n"
        "                _describe 'environment' envs\n"
        "            elif (( CURRENT == 4 )); then\n"
        "                _describe 'benchmark' benches\n"
        "            fi\n"
        "            ;;\n"
        f"        {envs_re})\n"
        "            if (( CURRENT == 3 )); then\n"
        "                _describe 'benchmark' benches\n"
        "            fi\n"
        "            ;;\n"
        "    esac\n"
        "}\n"
        "\n"
        "_run_single \"$@\"\n"
    )


def install_completion(dest):
    dest_dir = Path(dest).expanduser() if dest else Path.home() / ".zsh" / "completions"
    dest_dir.mkdir(parents=True, exist_ok=True)

    out = dest_dir / "_run_single"
    out.write_text(render_completion(str(Path(__file__).resolve())))
    print(f"Installed zsh completion to {out}")
    if str(dest_dir) not in os.environ.get("FPATH", ""):
        print(f"Add this to your ~/.zshrc if not already: fpath=({dest_dir} $fpath)")
    else:
        print("Reload completions with: autoload -U compinit && compinit")


def run_benchmark(env, benchmark):
    folder = ENV_FOLDERS[env]

    config_data = load_yaml(CONFIG_DEFAULT)
    board_name, bench, se = find_env_defaults(config_data, env, benchmark)
    defaults, readonly = build_defaults(board_name, bench, se)
    options = [opt for opt in OPTION_ORDER if opt in defaults]

    cfg_path = config_file_path(env, benchmark)
    saved = load_saved_config(cfg_path)

    app = RunSingleApp(env, benchmark, folder, options, defaults, saved, readonly, cfg_path)
    env_vars, target = app.run()
    if env_vars:
        parts = [f"{k}={v}" for k, v in env_vars.items()]
        folder_path = ROOT / ENV_FOLDERS[env]
        print(" ".join(parts) + f" make -C {folder_path} all flash {target}")
        proc = subprocess.Popen(
            ["make", "-C", str(folder_path), "all", "flash", target],
            env={**os.environ, **env_vars},
            start_new_session=True,
        )
        try:
            proc.wait()
        except KeyboardInterrupt:
            os.killpg(os.getpgid(proc.pid), signal.SIGINT)
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                os.killpg(os.getpgid(proc.pid), signal.SIGTERM)
                proc.wait()


def main():
    argv = sys.argv[1:]
    subcommands = {"run", "install-completion"}
    if argv and argv[0] not in subcommands and not argv[0].startswith("-"):
        argv = ["run"] + argv

    parser = argparse.ArgumentParser()
    subparsers = parser.add_subparsers(dest="command")

    run_p = subparsers.add_parser("run", help="Run a benchmark")
    run_p.add_argument("environment")
    run_p.add_argument("benchmark")

    inst_p = subparsers.add_parser("install-completion", help="Install zsh completion")
    inst_p.add_argument("--dest", default=None,
                        help="Destination directory (default: ~/.zsh/completions)")

    args = parser.parse_args(argv)

    if args.command == "install-completion":
        install_completion(args.dest)
    elif args.command == "run":
        run_benchmark(args.environment, args.benchmark)
    else:
        parser.print_help()


if __name__ == "__main__":
    main()
