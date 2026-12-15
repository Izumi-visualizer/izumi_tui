"""CLI and real-PTY integration checks; no interactive terminal required."""
import base64
import errno
import fcntl
import os
from pathlib import Path
import pty
import re
import select
import signal
import struct
import subprocess
import sys
import tempfile
import termios
import time


def check(condition, message):
    if not condition:
        raise AssertionError(message)


def main():
    binary = str(Path(sys.argv[1]).resolve())
    with tempfile.TemporaryDirectory(prefix="izumi-cli-") as temp:
        env = dict(os.environ, HOME=temp, TERM="xterm", LC_ALL="C")
        for option, expected in [("--help", b"Usage:"), ("-h", b"Usage:"),
                                 ("--version", b"izumi "), ("-v", b"izumi ")]:
            result = subprocess.run([binary, option], capture_output=True, env=env, timeout=5)
            check(result.returncode == 0 and expected in result.stdout, option)
        trace = Path(temp) / "trace.log"
        attached = Path(temp) / "lanes.log"

        def trace_text(label, first=0):
            return (f"Kanata\t0004\nI\t{first}\t0\t0\nL\t{first}\t0\t0x10: {label}\n"
                    f"S\t{first}\t0\tF\nC\t2\nR\t{first}\t0\t0\n")

        trace.write_text(trace_text("nop"))
        attached.write_text(trace_text("attached-initial", first=1))
        config = Path(temp) / ".config" / "izumi"
        config.mkdir(parents=True)
        reference = Path(temp) / "reference.log"
        reference.write_text(trace.read_text())
        (config / "config").write_text(f"open {reference}\n")
        master, slave = pty.openpty()
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 24, 80, 0, 0))
        process = subprocess.Popen([binary, str(trace)], stdin=slave, stdout=slave,
                                   stderr=slave, env=env, start_new_session=True,
                                   preexec_fn=lambda: fcntl.ioctl(0, termios.TIOCSCTTY, 0))
        os.close(slave)
        output = bytearray()
        consumed = 0

        def drain_until(marker):
            nonlocal consumed
            deadline = time.monotonic() + 5
            while time.monotonic() < deadline:
                index = output.find(marker, consumed)
                if index != -1:
                    consumed = index + len(marker)
                    return
                if not select.select([master], [], [], 0.1)[0]:
                    continue
                try:
                    data = os.read(master, 65536)
                except OSError as exc:
                    if exc.errno == errno.EIO:
                        break
                    raise
                if not data:
                    break
                output.extend(data)
                check(len(output) <= 1024 * 1024, "excessive terminal output")
            raise AssertionError(f"PTY did not display {marker!r}: {bytes(output[-1024:])!r}")

        try:
            drain_until(b"trace.log")
            os.write(master, b"\n")
            drain_until(b"Start: 0  Duration: 2 cycles")
            fcntl.ioctl(master, termios.TIOCSWINSZ, struct.pack("HHHH", 18, 15, 0, 0))
            os.kill(process.pid, signal.SIGWINCH)
            os.write(master, b"j")
            drain_until(b"...")
            os.write(master, b"\x1b")
            drain_until(b"trace.log")
            fcntl.ioctl(master, termios.TIOCSWINSZ, struct.pack("HHHH", 18, 70, 0, 0))
            os.kill(process.pid, signal.SIGWINCH)
            os.write(master, b":findinst nop\n:nohighlight\n:set show_empty_rows off\n")
            drain_until(b"off")
            os.write(master, b":attach " + os.fsencode(attached) + b"\n")
            drain_until(b"attached-initial")
            # Replacement while disabled must not interrupt typing. Enabling
            # must detect even a replacement with an unchanged timestamp.
            replacement = trace.with_suffix(".tmp")
            replacement.write_text(trace_text("discarded-version"))
            os.utime(replacement, ns=(trace.stat().st_atime_ns, trace.stat().st_mtime_ns))
            replacement.replace(trace)
            os.write(master, b":set watch_files on\n")
            drain_until(b"Reload? [y/N]")
            os.write(master, b"xn:set show_empty_rows on\n")
            drain_until(b"Empty rows: on")
            check(b"discarded-version" not in output, "cancelled trace was displayed")

            trace.write_text(trace_text("accepted-version"))
            drain_until(b"Reload? [y/N]")
            os.write(master, b"Y")
            drain_until(b"accepted-version")
            attached.write_text(trace_text("updated-lane", first=1))
            drain_until(b"Reload? [y/N]")
            os.write(master, b"y")
            drain_until(b"updated-lane")

            snapshots = Path(temp) / "snapshots"
            snapshots.mkdir()
            session = os.fsencode(snapshots / "debug session")
            other = Path(temp) / "other.log"
            other.write_text(trace_text("different-view"))
            os.write(master, b':createmarker 0 "entry"\n:savesession "' + session +
                     b'"\n:open ' + os.fsencode(other) + b'\n')
            drain_until(b"different-view")
            os.write(master, b':opensession "' + session + b'"\n')
            drain_until(b"updated-lane")
            check(b"../trace.log" in Path(os.fsdecode(session)).read_bytes(),
                  "session did not save a path relative to its own directory")

            os.write(master, b":set show_empty_rows off\n")
            drain_until(b"Empty rows: off")
            os.write(master, b":set show_empty_rows on\n")
            drain_until(b"Empty rows: on")
            # With xterm application keypad mode enabled, Up is SS3 A.
            os.write(master, b":\x1bOA\x1bOA\n")
            drain_until(b"Empty rows: off")
            os.write(master, b":set show_empty_rows on\n")
            drain_until(b"Empty rows: on")

            attached.write_text("Kanata\t0004\n!")
            drain_until(b"Reload? [y/N]")
            os.write(master, b"y")
            drain_until(b"Reload failed; keeping the open trace")
            os.write(master, b":findinst updated-lane\n:set watch_files off\n")
            drain_until(b"Empty rows: on")
            os.write(master, b":quit\n")
            while process.poll() is None:
                if select.select([master], [], [], 0.1)[0]:
                    try:
                        output.extend(os.read(master, 65536))
                    except OSError as exc:
                        if exc.errno != errno.EIO:
                            raise
                if len(output) > 1024 * 1024:
                    raise AssertionError("excessive terminal output")
                # wait() below has a timeout; poll loop also needs one.
                if time.monotonic() > started + 15:
                    raise AssertionError("quit timed out")
            check(process.wait(timeout=5) == 0, bytes(output).decode(errors="replace"))
            check(b"ERROR: AddressSanitizer" not in output and b"runtime error:" not in output,
                  "sanitizer diagnostic in terminal output")
            check(b"No result" not in output,
                  "CLI trace was not loaded into the focused panel after config-created panels")
            for rendition in (b"7", b"4"):  # Reverse video and underline.
                sgr = rb"\x1b\[(?:[0-9]+;)*" + rendition + rb"(?:;[0-9]+)*m"
                check(re.search(sgr, output) is not None, f"Search rendition {rendition!r} missing")
        finally:
            if process.poll() is None:
                process.kill()
            process.wait(timeout=5)
            os.close(master)
    print("PASS: CLI help/version and PTY startup/resize/reload/session/history/quit")


if __name__ == "__main__":
    started = time.monotonic()
    main()
