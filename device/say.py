"""Talk to the BirdLU board over USB.
  say.py "a sentence"                     the board sings it through its speaker
  say.py --dump out.wav "a sentence"      the board sends the sound back instead (WAV, mono, 44.1 kHz)
  say.py /info | /vol 40 | /punct 0 | /frames 1
Run with a Python that has pyserial, e.g. ~/.local/share/esptool-venv/bin/python device/say.py ...
"""
import struct, sys, time, wave
import serial

PORT = "/dev/ttyACM0"


def open_board():
    s = serial.Serial()
    s.port, s.baudrate, s.timeout, s.write_timeout = PORT, 115200, 0.5, 2
    # opening the port must not reset the board: Linux raises DTR and RTS on open, and pyserial then lowers DTR
    # first; DTR low with RTS high is the ESP32's reset. Keeping DTR high while RTS drops never resets it.
    s.dtr, s.rts = True, False
    s.open()
    time.sleep(0.3)
    # opening the port can still restart the board (then it needs ~20 s to build its voice): ask until it answers
    end = time.time() + 40
    while time.time() < end:
        try:
            s.write(b"/info\n")
        except serial.SerialTimeoutException:
            pass
        t = time.time() + 2
        while time.time() < t:
            l = s.readline().decode("utf-8", "replace").strip()
            if l.startswith("BirdLU board:"):
                time.sleep(0.2)
                s.reset_input_buffer()
                return s
    sys.exit("the board did not answer")


def lines(s, until=("done",), wait=60):
    end = time.time() + wait
    while time.time() < end:
        l = s.readline().decode("utf-8", "replace").strip()
        if not l:
            continue
        yield l
        if l.startswith(until) or l.startswith("BirdLU board:") and until == ("info",):
            return


def main(argv):
    s = open_board()
    if argv and argv[0] == "--dump":
        out, text = argv[1], " ".join(argv[2:])
        s.write(("/dump " + text + "\n").encode())
        for l in lines(s, until=("DUMP",)):
            print(l)
        n = int(l.split()[1])
        raw = b""
        end = time.time() + 120
        while len(raw) < 2 * n and time.time() < end:
            raw += s.read(2 * n - len(raw))
        with wave.open(out, "wb") as w:
            w.setnchannels(1); w.setsampwidth(2); w.setframerate(44100); w.writeframes(raw)
        print(f"{out}: {len(raw) // 2} of {n} samples")
        for l in lines(s):
            if l != "END":
                print(l)
        return
    text = " ".join(argv)
    s.write((text + "\n").encode())
    for l in lines(s, until=("info",) if text.startswith("/") else ("done",)):
        print(l)


if __name__ == "__main__":
    main(sys.argv[1:])
