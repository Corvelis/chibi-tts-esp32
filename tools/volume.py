"""Set or query speaker volume; verify it with a separate read on the same connection."""
import argparse
import re
import time


def read_lines(port, seconds):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        line = port.readline().strip()
        if line:
            yield line


def identify(port):
    for _ in range(10):
        port.write(b'?\n')
        for line in read_lines(port, 1):
            if line.startswith((b'CHIBI 2 CoreS3 ', b'CHIBI 2 CoreP4X ', b'CHIBI 2 StopWatch ')):
                return line.decode('utf-8', errors='replace')
    raise TimeoutError('No chibi-tts reply. Check the port and close other serial monitors.')


def volume(port, level=None):
    if level is not None:
        if level not in range(101):
            raise ValueError('Volume must be between 0 and 100.')
        port.write(f'VOL {level}\n'.encode('ascii'))
    # A new USB transaction can release a delayed response. Confirm using a read,
    # never repeat a playback command or change the level a second time.
    matches = 0
    for _ in range(4):
        port.write(b'VOL\n')
        for line in read_lines(port, .55):
            if line.startswith(b'ERROR'):
                raise RuntimeError(line.decode('utf-8', errors='replace'))
            reply = re.fullmatch(rb'VOL (\d+) raw=(\d+)', line)
            if reply:
                value = int(reply[1])
                if level is None:
                    return value
                if value == level:
                    matches += 1
                    if matches >= 2:
                        return value
    raise TimeoutError('Volume could not be confirmed. Check the device display.')


def main():
    import serial
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--port', required=True)
    p.add_argument('level', nargs='?', type=int, choices=range(101), metavar='0..100')
    args = p.parse_args()
    with serial.Serial(None, 115200, timeout=.15, write_timeout=2) as port:
        port.dtr = port.rts = False
        port.port = args.port
        port.open()
        print(identify(port))
        print(f'VOL {volume(port, args.level)}%')


if __name__ == '__main__':
    main()
