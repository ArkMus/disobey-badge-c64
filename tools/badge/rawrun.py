"""Run a script on the badge via raw REPL at 460800 baud: rawrun.py script.py [timeout]"""
import serial, sys, time
s = serial.Serial(None, 460800, timeout=0.1)
s.port = '/dev/ttyUSB0'; s.dtr = False; s.rts = False; s.open()
time.sleep(9); s.read(200000)
s.write(b'\r\x03\x03'); time.sleep(0.3); s.write(b'\x03'); time.sleep(0.3); s.read(100000)
s.write(b'\x01'); time.sleep(0.3)
r = s.read(10000)
if b'raw REPL' not in r:
    print('no raw repl:', r[-300:]); sys.exit(1)
data = open(sys.argv[1], 'rb').read()
for i in range(0, len(data), 64):
    s.write(data[i:i+64]); time.sleep(0.01)
s.write(b'\x04')
out = b''; t = time.time(); lim = float(sys.argv[2]) if len(sys.argv) > 2 else 60
while time.time() - t < lim:
    out += s.read(4096)
    if out.count(b'\x04') >= 2: break
s.write(b'\x02')
print(out.decode('utf8', 'replace').replace('\x04', '\n[EOT]\n'))
