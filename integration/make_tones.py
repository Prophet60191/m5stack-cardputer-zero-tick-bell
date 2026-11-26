#!/usr/bin/env python3
"""Create five original, normalized PCM alert sounds."""
import math, struct, sys, wave
from pathlib import Path
out=Path(sys.argv[1]); out.mkdir(parents=True,exist_ok=True)
patterns={
  "BELL":[(660,.22),(880,.40)],
  "CHIME":[(523.25,.18),(659.25,.18),(783.99,.34)],
  "PULSE":[(440,.12),(0,.09),(440,.12),(0,.09),(554.37,.34)],
  "MARIMBA":[(392,.13),(493.88,.13),(587.33,.16),(783.99,.38)],
  "DIGITAL":[(1046.50,.10),(784,.10),(1046.50,.10),(0,.09),(523.25,.36)],
}
rate=24000
for name, pattern in patterns.items():
    frames=bytearray()
    for freq,duration in pattern:
        for i in range(round(rate*duration)):
            t=i/rate
            envelope=max(0,min(1,t/.012,(duration-t)/.045))*math.exp(-t*1.9)
            phase=2*math.pi*freq*t
            amp=(math.sin(phase)+.15*math.sin(2*phase))*envelope if freq else 0
            frames.extend(struct.pack('<h',round(amp*8200)))
    with wave.open(str(out/(name+".wav")),"wb") as wav:
        wav.setparams((1,2,rate,0,"NONE","not compressed"));wav.writeframes(frames)
