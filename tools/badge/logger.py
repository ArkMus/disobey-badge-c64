"""Log the badge serial console for 20 minutes: logger.py [out.log]"""
import serial, sys, time, os
open('/tmp/c64_logger.pid', 'w').write(str(os.getpid()))
s = serial.Serial(None, 460800, timeout=0.2); s.port = '/dev/ttyUSB0'; s.dtr = False; s.rts = False; s.open()
with open(sys.argv[1] if len(sys.argv) > 1 else 'badge_serial.log', 'wb') as f:
    t = time.time()
    while time.time() - t < 1200:
        d = s.read(4096)
        if d: f.write(d); f.flush()
