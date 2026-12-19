# Run by ctest: python3 tests/test_app.py path/to/ttymd path/to/sample/images
import fcntl, os, pty, select, shutil, signal, struct, subprocess, sys, tempfile, termios, time
import zlib

ttymd, images = sys.argv[1], sys.argv[2]
work = tempfile.mkdtemp(prefix="ttymd-test-app")

# a file name must not be able to drive the terminal through an error message
for args in (["no\x1b]0;x\x07.md"], ["--\x1b]0;x\x07"]):
    out = subprocess.run([ttymd] + args, capture_output=True, timeout=20, cwd=work)
    assert out.returncode != 0 and out.stderr, out
    assert b"\x1b" not in out.stderr and b"\x07" not in out.stderr, out.stderr

# leaving by Ctrl-C or a signal must free the pictures held by a Kitty terminal, as q does
shutil.copy(os.path.join(images, "photo.png"), work)
with open(os.path.join(work, "a.md"), "w") as f:
    f.write("![p](photo.png)\n")
for how in ("ctrl-c", "sigterm", "sighup"):
    pid, tty = pty.fork()
    if pid == 0:
        env = {"TERM": "xterm-kitty", "PATH": "/usr/bin:/bin", "HOME": work,
               "ASAN_OPTIONS": "detect_leaks=0"}
        os.chdir(work)
        os.execve(ttymd, [ttymd, "a.md"], env)
    fcntl.ioctl(tty, termios.TIOCSWINSZ, struct.pack("HHHH", 40, 100, 1000, 800))
    seen = b""

    def read_until(what):
        global seen
        end = time.time() + 20
        while what is None or what not in seen:
            assert time.time() < end, "%s: never saw %r" % (how, what)
            if select.select([tty], [], [], 0.1)[0]:
                try:
                    chunk = os.read(tty, 65536)
                except OSError:
                    chunk = b""
                if not chunk:
                    assert what is None, "%s: ttymd ended before %r" % (how, what)
                    return
                seen += chunk
                if b"\x1b[6n" in chunk:  # FTXUI asks where the cursor is
                    os.write(tty, b"\x1b[1;1R")

    read_until(b"a=T")
    if how == "ctrl-c":
        os.write(tty, b"\x03")
    else:
        os.kill(pid, getattr(signal, how.upper()))
    read_until(None)  # everything until it exits
    status = os.waitpid(pid, 0)[1]
    want = 0 if how == "ctrl-c" else getattr(signal, how.upper())  # it still dies of a signal
    assert status == want, "%s: exit status %d" % (how, status)
    # the last thing said about the picture must be to delete it, not to send it again
    assert seen.rfind(b"a=d") > seen.rfind(b"a=T"), "%s left the picture behind" % how
    os.close(tty)
# an unknown theme is an error that names the themes
for args in (["--theme", "nope", "a.md"], ["a.md", "--theme"]):
    out = subprocess.run([ttymd] + args, capture_output=True, timeout=20, cwd=work)
    assert out.returncode == 2, out
    for name in (b"terminal", b"catppuccin-mocha", b"catppuccin-latte", b"gruvbox-dark"):
        assert name in out.stderr, out.stderr

# the default uses the terminal's palette; a built-in theme uses its own colours
with open(os.path.join(work, "code.md"), "w") as f:
    f.write("```py\ndef f():  # why\n```\n")


def screen_of(args, doc="code.md", keys=b"", term="xterm-256color"):
    pid, tty = pty.fork()
    if pid == 0:
        env = {"TERM": term, "COLORTERM": "truecolor", "PATH": "/usr/bin:/bin",
               "HOME": work, "ASAN_OPTIONS": "detect_leaks=0"}
        os.chdir(work)
        os.execve(ttymd, [ttymd] + args + [doc], env)
    fcntl.ioctl(tty, termios.TIOCSWINSZ, struct.pack("HHHH", 40, 100, 1000, 800))
    out, quitting, end, mark = b"", False, time.time() + 20, 0
    while time.time() < end:
        if not select.select([tty], [], [], 0.1)[0]:
            continue
        try:
            chunk = os.read(tty, 65536)
        except OSError:
            break
        if not chunk:
            break
        out += chunk
        if b"\x1b[6n" in chunk:
            os.write(tty, b"\x1b[1;1R")
        if b"q quit" in out and keys:
            os.write(tty, keys)
            keys, mark = b"", len(out)
            continue
        if b"q quit" in out[mark:] and not quitting and (term != "xterm-kitty" or b"a=T" in out):
            quitting = True
            os.write(tty, b"q")
    assert os.waitpid(pid, 0)[1] == 0 and quitting, out
    os.close(tty)
    return out


plain_screen = screen_of([])
assert b"38;2;" not in plain_screen
assert b"\x1b[90m" not in plain_screen  # palette grey is the background on some themes
assert b"38;2;203;166;247" in screen_of(["--theme", "catppuccin-mocha"])  # a keyword
assert b"38;2;136;57;239" in screen_of(["--theme", "catppuccin-latte"])
assert b"38;2;251;73;52" in screen_of(["--theme", "gruvbox-dark"])

# Kitty gets a flowchart as a picture, with nothing else installed
with open(os.path.join(work, "flow.md"), "w") as f:
    f.write("```mermaid\ngraph TD\n A{Ready?} -->|yes| B[(Store)]\n```\n")
assert b"Ready?" not in screen_of([], "flow.md", term="xterm-kitty")  # not as text or source

# without real pixels a small picture is drawn at twice its size: 100 px on 10 px cells
def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


with open(os.path.join(work, "white.png"), "wb") as f:
    f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 100, 40, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress((b"\x00" + b"\xff" * 300) * 40)) + chunk(b"IEND", b""))
with open(os.path.join(work, "white.md"), "w") as f:
    f.write("![w](white.png)\n")
blocks = screen_of([], "white.md")
assert "\u2588".encode() * 20 in blocks and "\u2588".encode() * 21 not in blocks, blocks
# a closed section shows only its summary until t, or a click on it
with open(os.path.join(work, "fold.md"), "w") as f:
    f.write("<details>\n<summary>Summary</summary>\n\nsecretword\n\n</details>\n")
assert b"secretword" not in screen_of([], "fold.md")
assert b"secretword" in screen_of([], "fold.md", b"t")
assert b"secretword" in screen_of([], "fold.md", b"\x1b[<0;6;1M\x1b[<0;6;1m")
shutil.rmtree(work)
print("PASS")
