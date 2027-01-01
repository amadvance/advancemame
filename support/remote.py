#!/usr/bin/env python3
"""
Control a game started with the option -debug_remote of AdvanceMAME.

The game waits stopped for the commands. Each argument is a command, executed
in order up to the first error. Without commands they are read from the
standard input, one for each line.

Usage: remote.py <socket> [command]...

Example:
    advmame pacman -debug_remote /tmp/advancemame/r.sock ... &
    remote.py /tmp/advancemame/r.sock "run 600" "press coin1 5" "run 60" snap

Commands:
    run <frames>                      run some frames, and stop again
    press <input> <frames>            press an input for some frames
    hold <input>                      press an input until released
    analog <control> <value> [frames] set an analog control
    release [input]                   release an input, or all of them
    inputs                            list the inputs of the game
    dip [name[=setting]]              list the DIP switches, or change one
    snap [file]                       write a PNG with the last frame of run
    record_start [file]               record the next frames in <file>.mng and
                                      <file>.wav
    record_stop                       stop the recording
    save <name>                       save the state
    load <name>                       load a state, and its active inputs
    read <cpu>:<hex address>:<length> dump the memory of a CPU
    write <cpu>:<hex address> <hex byte>...
                                      write the memory of a CPU
    regs [cpu]                        show the registers of the CPUs
    startup                           save the current time as the startup time of
                                      the game, skipped at high speed
    reset                             reset the game at the next run
    play                              run at normal speed with the real inputs
    stop                              stop the game after play
    status                            show the game and the frame
    quit                              exit, and wait for the end of the process

It can also be imported, to use the result of a command to choose the next one:
    from remote import Remote
    r = Remote("/tmp/advancemame/r.sock")
    while r.read(0, 0x4e00, 1) != b"\\x03":
        r.command("run 1")
"""

import os
import socket
import sys
import time

class RemoteError(Exception):
    pass

class Remote:
    def __init__(self, path, timeout=10):
        # the game may be still starting
        limit = time.monotonic() + timeout
        while True:
            self.socket = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            try:
                self.socket.connect(path)
                break
            except (FileNotFoundError, ConnectionRefusedError) as e:
                self.socket.close()
                if time.monotonic() > limit:
                    raise RemoteError('unable to connect to %s: %s' % (path, e.strerror))
                time.sleep(0.1)
        self.file = self.socket.makefile('r', encoding='utf-8', errors='replace')

    def command(self, text):
        """Execute a command, and return the lines of the answer. The last one is the result."""
        # the game has another current directory
        words = text.split(None, 1)
        if len(words) == 2 and words[0] in ('snap', 'record_start'):
            text = words[0] + ' ' + os.path.abspath(words[1].strip())
        lines = []
        try:
            self.socket.sendall(text.encode() + b'\n')
            for line in self.file:
                line = line.rstrip('\n')
                if line.startswith('error '):
                    raise RemoteError(line[6:])
                lines.append(line)
                if line.startswith('ok '):
                    if words and words[0] == 'quit':
                        # the connection is closed by the end of the process
                        self.file.read()
                    return lines
        except (BrokenPipeError, ConnectionResetError):
            pass
        raise RemoteError('the game exited')

    def read(self, cpu, address, length):
        """Read the memory of a CPU."""
        lines = self.command('read %d:%x:%d' % (cpu, address, length))
        return b''.join(bytes.fromhex(line.split(':')[1]) for line in lines[:-1])

def main():
    if len(sys.argv) < 2 or sys.argv[1] in ('-h', '--help'):
        print(__doc__.strip())
        return 0 if len(sys.argv) >= 2 else 2
    try:
        remote = Remote(sys.argv[1])
        for text in sys.argv[2:] or (line.strip() for line in sys.stdin):
            if text:
                print('\n'.join(remote.command(text)), flush=True)
    except RemoteError as e:
        print('error %s' % e, file=sys.stderr)
        return 1
    return 0

if __name__ == '__main__':
    sys.exit(main())
