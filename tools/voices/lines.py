"""The radio lines of the missions, read from src/ds_campaign.c: every string of the ph_* tables but
the objectives, the lists of lines for a kill, with "%d to go" spelt out for each number the game can show. Each line has a file
name made from its words, the same as voice_name() in src/ds_voice.c."""
import os, re

SRC = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'src', 'ds_campaign.c')

def name(s):
    return re.sub(r'[^a-z0-9]+', '-', s.lower()).strip('-')[:60].strip('-')

def lines(path=SRC):
    out = []
    for table in re.findall(r'static const ds_phase_t ph_\w+\[\] = \{\n(.*?)\n\};', open(path).read(), re.S):
        for entry in re.split(r'\n    (?=\{ K_)', '\n' + table):
            if 'K_' not in entry:
                continue
            f = [x.strip() for x in entry.strip(' {\n').split(',')[:5]]
            most = int(f[4]) if f[0] == 'K_SERIALS' else int(f[2])
            for s in re.findall(r'"((?:[^"\\]|\\.)*)"', re.sub(r'\.goal = "[^"]*"', '', entry)):
                for t in [s.replace('%d', str(n)) for n in range(most - 1, 0, -1)] if '%d' in s else [s]:
                    if t not in out:
                        out.append(t)
    for s in re.findall(r'#define \w+_DOWN "([^"]*)"', open(path).read()):      # the lists of lines for a kill
        out += [t for t in s.split('|') if t not in out]
    out += [t for t in re.findall(r'\bradio\("([^"]+)"', open(path).read()) if t not in out]
    out += [t for t in re.findall(r'^      "([^"]+)" \},$', open(os.path.join(os.path.dirname(path), 'ds_bridge.c')).read(), re.M) if t not in out]     # the missions' descriptions
    assert len({name(t) for t in out}) == len(out), 'two lines share a file name'
    return out

if __name__ == '__main__':
    for t in lines():
        print(name(t) + '|' + t)
