#!/usr/bin/env python3
"""Cuts the loop shown behind the main menu's entries from the player's own clips.

  make_menu_video.py CLIPS_DIR OUT.mkv

Every shot is (clip, in, out, crop x, mirrored, slow-down). Shots melt into each
other and the last one into the first, so the end meets the start exactly."""
import subprocess, sys
W, H, FPS, FADE = 656, 528, 24, 14          # the title screen's opening is 820 x 660; FADE in frames
SHOTS = [
    ('clip15', 4.20,  8.80,  48, 0, 1.0),    # Vader comes down the ramp
    ('clip15', 9.05, 13.00,  30, 0, 1.0),    # the Royal Guard and the stormtroopers in the hangar
    ('hoth',  13.70, 15.12,  85, 0, 2.0),    # two walkers
    ('hoth',  30.42, 31.80, 110, 0, 2.0),    # the feet of a walker
    ('clip12', 3.30,  6.90,   0, 1, 1.0),    # the helmet
    ('clip12', 9.20, 12.60,  50, 0, 1.0),    # the meditation chamber
    ('clip19', 1.60,  5.70,   0, 0, 1.0),    # the Emperor, Death Star
    ('clip19', 6.10,  9.60,   0, 1, 1.0),    # the Emperor, closer; the crop leaves out the shoulder in front
    ('ds2',    0.33,  1.12,  95, 0, 2.0),    # the Death Star fires
    ('ds2',    1.25,  2.75,  95, 0, 1.8),
    ('sbike',  0.35,  1.55,  60, 0, 1.6),    # two scout troopers
    ('sbike',  2.17,  3.20,  40, 0, 1.6),
    ('clip12',16.35, 18.62,   0, 1, 1.25),   # Vader and Boba Fett
    ('clip12',19.10, 20.60,  95, 0, 1.6),    # Boba Fett
    ('clip15',17.75, 21.20,  20, 0, 1.0),    # the Emperor comes down the ramp
    ('clip15',23.75, 26.20,   0, 0, 1.0),    # Vader bows
    ('clip15',26.45, 28.85,  40, 0, 1.0),    # the Emperor
]
src, out = sys.argv[1:3]
args, flt, n = [], [], []
for i, (c, a, b, x, mir, slow) in enumerate(SHOTS + SHOTS[:1]):
    f = round((b - a) * slow * FPS); n.append(f)
    args += ['-ss', '%.4f' % a, '-t', '%.4f' % (b - a + 0.2 / slow), '-i', '%s/%s.mp4' % (src, c)]
    s = '[%d:v]' % i
    if slow != 1: s += 'setpts=%g*(PTS-STARTPTS),minterpolate=fps=%d:mi_mode=mci:mc_mode=aobmc:me_mode=bidir:vsbmc=1:scd=none,' % (slow, FPS)
    s += 'fps=%d,deblock=filter=weak:block=8,hqdn3d=1.2:1:3:3,crop=ih*%d/%d:ih:%d:0,' % (FPS, W, H, x)
    if mir: s += 'hflip,'
    if i in (0, len(SHOTS)): s += 'eq=gamma=1.45:saturation=1.1,'       # the first shot is almost black
    s += 'scale=%d:%d:flags=lanczos,unsharp=5:5:0.35:5:5:0,setsar=1,tpad=stop_mode=clone:stop=24,trim=end_frame=%d,setpts=N/(%d*TB),format=yuv420p,settb=1/%d[s%d]' % (W, H, f, FPS, FPS, i)
    flt.append(s)
last, at = 's0', 0
for i in range(1, len(n)):
    at += n[i - 1] - FADE
    flt.append('[%s][s%d]xfade=transition=fade:duration=%.6f:offset=%.6f,settb=1/%d[x%d]' % (last, i, FADE / FPS, at / FPS, FPS, i)); last = 'x%d' % i
flt.append('[%s]trim=start_frame=%d:end_frame=%d,setpts=N/(%d*TB)[v]' % (last, FADE, FADE + at, FPS))
print('%d frames, %.2f s' % (at, at / FPS))
p = subprocess.run(['ffmpeg', '-v', 'error', '-y'] + args + ['-filter_complex', ';'.join(flt), '-map', '[v]', '-r', str(FPS), '-c:v', 'ffv1', out])
sys.exit(p.returncode)
