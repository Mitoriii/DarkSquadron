"""Apply a `git diff` to a source tree, with nothing but Python.

Strict: every hunk must match the file exactly where the patch says. That is
what is wanted here, since the patch is made against one known commit.
Handles changed files and new files (text only), which is all the patch has.
"""
import os, re

_HUNK = re.compile(rb'^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@')


def _files(patch):
    """[(path, is_new, [hunk])], a hunk being (old_start, old_lines, new_lines)."""
    lines = patch.splitlines(keepends=True)
    out = []; i = 0; n = len(lines)
    while i < n:
        if not lines[i].startswith(b'diff --git '):
            i += 1
            continue
        i += 1
        old = new = None
        while i < n and not lines[i].startswith(b'diff --git ') and not lines[i].startswith(b'@@ '):
            if lines[i].startswith(b'--- '):
                old = lines[i][4:].strip()
            elif lines[i].startswith(b'+++ '):
                new = lines[i][4:].strip()
            elif lines[i].startswith((b'Binary files', b'GIT binary patch', b'rename ', b'deleted file')):
                raise ValueError('unsupported entry in the patch: ' + lines[i].decode('latin1').strip())
            i += 1
        if new is None:
            continue
        path = new.decode('utf-8')
        if not path.startswith('b/'):
            raise ValueError('unexpected path in the patch: ' + path)
        hunks = []
        while i < n and lines[i].startswith(b'@@ '):
            m = _HUNK.match(lines[i])
            if not m:
                raise ValueError('bad hunk header: ' + lines[i].decode('latin1').strip())
            old_start = int(m.group(1))
            old_count = int(m.group(2)) if m.group(2) is not None else 1
            new_count = int(m.group(4)) if m.group(4) is not None else 1
            i += 1
            a = []; b = []; last = None
            while i < n and (len(a) < old_count or len(b) < new_count or lines[i].startswith(b'\\')):
                ln = lines[i]; tag = ln[:1]; body = ln[1:]
                if tag == b' ':
                    a.append(body); b.append(body); last = 'ab'
                elif tag == b'-':
                    a.append(body); last = 'a'
                elif tag == b'+':
                    b.append(body); last = 'b'
                elif tag == b'\\':            # "\ No newline at end of file": the line before it
                    if last and 'a' in last:
                        a[-1] = a[-1][:-1] if a[-1].endswith(b'\n') else a[-1]
                    if last and 'b' in last:
                        b[-1] = b[-1][:-1] if b[-1].endswith(b'\n') else b[-1]
                else:
                    raise ValueError('bad line in a hunk of %s: %r' % (path, ln[:40]))
                i += 1
            hunks.append((old_start, a, b))
        out.append((path[2:], old == b'/dev/null', hunks))
    return out


def apply_patch(patch_path, root):
    """Apply to the tree at `root`. Returns the list of files written."""
    with open(patch_path, 'rb') as f:
        files = _files(f.read())
    plan = []
    for path, is_new, hunks in files:
        full = os.path.join(root, *path.split('/'))
        if is_new:
            if os.path.exists(full):
                raise ValueError('%s already exists: is the tree already patched?' % path)
            plan.append((full, b''.join(b''.join(b) for _, a, b in hunks)))
            continue
        with open(full, 'rb') as f:
            old = f.read().splitlines(keepends=True)
        new = []; pos = 0
        for old_start, a, b in hunks:
            at = old_start - 1 if a else old_start
            if at < pos or old[at:at + len(a)] != a:
                raise ValueError('%s: the patch does not match at line %d (wrong version of the tree, or already patched)' % (path, old_start))
            new += old[pos:at] + b
            pos = at + len(a)
        new += old[pos:]
        plan.append((full, b''.join(new)))
    for full, data in plan:                 # nothing is written unless everything matched
        os.makedirs(os.path.dirname(full), exist_ok=True)
        with open(full, 'wb') as f:
            f.write(data)
    return [p for p, d in plan]
