"""Compiles a component for the host and loads it."""
import ctypes
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def load(name):
    src = ROOT / "components" / name
    out = Path(tempfile.mkdtemp()) / f"{name}.so"
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-shared", "-fPIC", "-I", src / "include",
                    *sorted(src.glob("*.c")), "-o", out], check=True)
    return ctypes.CDLL(str(out))
