#!/bin/bash
# radio.sh IN.wav OUT.wav : a dry voice through a radio: narrow band, drive, hiss, a click at both ends
ffmpeg -v error -y -i "$1" -f lavfi -i "anoisesrc=c=white:a=0.030:r=44100:seed=7" -f lavfi -i "anoisesrc=c=white:a=0.5:r=44100:d=0.05:seed=3" -filter_complex "
[0:a]aresample=44100,aformat=channel_layouts=mono,silenceremove=start_periods=1:start_threshold=-50dB:start_silence=0.06,areverse,silenceremove=start_periods=1:start_threshold=-50dB:start_silence=0.06,areverse,highpass=f=500,highpass=f=500,lowpass=f=2700,lowpass=f=2700,acompressor=threshold=-30dB:ratio=10:attack=2:release=60:makeup=8,volume=9dB,asoftclip=type=atan:threshold=0.5,acrusher=bits=7:mode=log:mix=0.35:samples=4,highpass=f=450,lowpass=f=2900,lowpass=f=2900,equalizer=f=1700:t=q:w=1.2:g=5,adelay=180,apad=pad_dur=0.12[v];
[1:a]highpass=f=600,lowpass=f=3000[h];
[v][h]amix=inputs=2:duration=first:normalize=0[m];
[2:a]bandpass=f=1500:w=1800,afade=t=out:st=0.015:d=0.035,asplit[c1][c2];
[c1]apad=pad_dur=0.01[a1];
[a1][m][c2]concat=n=3:v=0:a=1,loudnorm=I=-17:TP=-2:LRA=7,aresample=44100[o]" -map "[o]" "$2"
