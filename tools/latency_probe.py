#!/usr/bin/env python3
"""Capture rolling timing windows without turning on per-report logging.

Opening the USB UART can reset this board. Keep one connection for the whole
sweep; wait for boot before sending commands. No bonds/NVS are erased.
"""
import argparse
from pathlib import Path
import time
import serial

parser = argparse.ArgumentParser()
parser.add_argument('--port', default='/dev/ttyUSB0')
parser.add_argument('--ps3', help='Existing saved PS3 address, if manual paging is needed')
parser.add_argument('--output', type=Path, default=Path('latency-sweep.txt'))
parser.add_argument('--window', type=float, default=8)
args = parser.parse_args()
port = serial.Serial()
port.port, port.baudrate, port.timeout = args.port, 115200, .1
port.dtr = port.rts = False
port.open()
args.output.parent.mkdir(parents=True, exist_ok=True)
with args.output.open('wb') as log:
    def drain(seconds):
        until = time.monotonic() + seconds
        while time.monotonic() < until:
            data = port.read(4096)
            if data:
                log.write(data)
                log.flush()
    def command(text):
        print('Sending:', text, flush=True)
        log.write(('\n# ' + text + '\n').encode())
        port.write((text + '\n').encode())
        port.flush()
        drain(.5)
    try:
        drain(10)
        command('diag off')
        if args.ps3:
            command('ps3 connect ' + args.ps3)
            drain(5)
        command('status')
        for period, flow in [(40, 'off'), (40, 'on'), (10, 'on'), (8, 'on')]:
            command('ps3 interval ' + str(period))
            command('ps3 flow ' + flow)
            drain(2)
            command('latency reset')
            drain(args.window)
            command('latency')
            command('status')
        # Conservative boot default remains until gameplay stability is established.
        command('ps3 interval 40')
        command('ps3 flow on')
        command('screen system')
        command('rot off')
    finally:
        port.close()
print('Saved:', args.output)
