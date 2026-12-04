#!/usr/bin/env python3
"""Exercise the production RF observation policy with ASan and UBSan."""

import os
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def run_observation_tests(firmware, compiler, *, leak_check=True):
    with tempfile.TemporaryDirectory(prefix="legion-observation-") as folder:
        binary = Path(folder) / "observation-tests"
        subprocess.run(
            [
                compiler,
                "-std=c++20",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-Wformat-security",
                "-g",
                "-O1",
                "-fsanitize=address,undefined",
                "-fno-omit-frame-pointer",
                "-I",
                str(Path(firmware) / "src/modules"),
                str(ROOT / "tests/observation/test_observation.cpp"),
                "-o",
                str(binary),
            ],
            check=True,
        )
        subprocess.run(
            [str(binary)],
            check=True,
            env={
                **os.environ,
                "ASAN_OPTIONS": f"detect_leaks={int(leak_check)}",
                "UBSAN_OPTIONS": "halt_on_error=1",
            },
        )


def run_stream_reader_tests(firmware, compiler, *, leak_check=True):
    source = (Path(firmware) / "src/mesh/StreamAPI.cpp").read_text()
    begin = source.index("int32_t StreamAPI::readStream()")
    end = source.index("/// Encode the stream marker", begin)
    with tempfile.TemporaryDirectory(prefix="legion-api-") as folder:
        work = Path(folder)
        (work / "production_reader.inc").write_text(source[begin:end])
        binary = work / "reader-tests"
        subprocess.run(
            [
                compiler,
                "-std=c++20",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-Wformat-security",
                "-O1",
                "-g",
                "-fsanitize=address,undefined",
                "-fno-omit-frame-pointer",
                "-I",
                str(work),
                "-I",
                str(Path(firmware) / "src/modules"),
                str(ROOT / "tests/observation/test_stream_reader.cpp"),
                "-o",
                str(binary),
            ],
            check=True,
        )
        subprocess.run(
            [str(binary)],
            check=True,
            env={
                **os.environ,
                "ASAN_OPTIONS": f"detect_leaks={int(leak_check)}",
                "UBSAN_OPTIONS": "halt_on_error=1",
            },
        )


def run_profiler_tests(firmware, compiler, *, leak_check=True):
    with tempfile.TemporaryDirectory(prefix="legion-profile-") as folder:
        work = Path(folder)
        (work / "DebugConfiguration.h").write_text(
            "#pragma once\n#undef LOG_INFO\nvoid profileTestLog(const char *, ...);\n#define LOG_INFO(...) profileTestLog(__VA_ARGS__)\n"
        )
        binary = work / "profile-tests"
        subprocess.run(
            [
                compiler,
                "-std=c++20",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-Wformat-security",
                "-O1",
                "-g",
                "-fsanitize=address,undefined",
                "-fno-omit-frame-pointer",
                "-DLEGION_DEVELOPER_PROFILE=1",
                "-I",
                str(work),
                "-I",
                str(ROOT / "tests/hardware/stubs"),
                "-I",
                str(Path(firmware) / "src/modules"),
                str(Path(firmware) / "src/modules/LegionProfiler.cpp"),
                str(ROOT / "tests/observation/test_profiler.cpp"),
                "-o",
                str(binary),
            ],
            check=True,
        )
        subprocess.run(
            [str(binary)],
            check=True,
            env={
                **os.environ,
                "ASAN_OPTIONS": f"detect_leaks={int(leak_check)}",
                "UBSAN_OPTIONS": "halt_on_error=1",
            },
        )
