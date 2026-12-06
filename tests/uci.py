import queue
import subprocess
import sys
import threading
import time


def main(executable):
    with subprocess.Popen([executable], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE, text=True, bufsize=1) as engine:
        lines = queue.Queue()
        threading.Thread(target=lambda: [lines.put(line.strip()) for line in engine.stdout],
                         daemon=True).start()

        def send(command):
            engine.stdin.write(command + "\n")
            engine.stdin.flush()

        def expect(prefix, timeout=5):
            end = time.monotonic() + timeout
            while time.monotonic() < end:
                try:
                    line = lines.get(timeout=max(0.01, end - time.monotonic()))
                except queue.Empty:
                    break
                if line.startswith(prefix):
                    return line
            raise AssertionError(f"UCI did not send {prefix!r}")

        try:
            send("uci")
            expect("uciok")
            send("isready")
            expect("readyok")
            send("setoption name MultiPV value 3")
            send("position startpos moves e2e4 e7e5")
            send("go depth 2")
            expect("info depth 2 multipv 3")
            assert expect("bestmove ").split()[1] != "0000"
            send("go infinite")
            send("isready")
            expect("readyok")
            send("stop")
            assert expect("bestmove ").split()[1] != "0000"
            send("position startpos")
            send("go searchmoves e2e4 nodes 100")
            assert expect("bestmove ").split()[1] == "e2e4"
            for control in ("movetime 45", "wtime 300 btime 200 winc 10 movestogo 4"):
                begin = time.monotonic()
                send("go " + control)
                assert expect("bestmove ", timeout=1.5).split()[1] != "0000"
                assert time.monotonic() - begin < 1.5
            send("go ponder")
            send("ponderhit")
            assert expect("bestmove ").split()[1] != "0000"
        finally:
            send("quit")
            engine.wait(timeout=3)


if __name__ == "__main__":
    main(sys.argv[1])
