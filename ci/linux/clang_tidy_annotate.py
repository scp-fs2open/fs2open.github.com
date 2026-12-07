#!/usr/bin/env python3
"""Turn a clang-tidy -export-fixes file into GitHub error annotations, with line numbers matching a given commit.

A pull_request job checks out GitHub's merge of the PR into its base, so clang-tidy's offsets refer to the merged
files, but GitHub displays the annotations against the PR head.  Each line is translated through the diff between
the checked-out HEAD and the head commit.

Usage: clang_tidy_annotate.py <fixes.yaml> [<head commit>]
"""

import os
import re
import subprocess
import sys

import yaml

HUNK_RE = re.compile(r'^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@', re.MULTILINE)


def git(*args):
    return subprocess.run(['git'] + list(args), stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, check=False)


def offset_to_line_col(path, offset):
    with open(path, 'rb') as f:
        content = f.read()
    if offset > len(content):
        return None
    line_start = content.rfind(b'\n', 0, offset) + 1
    return content.count(b'\n', 0, offset) + 1, offset - line_start + 1


class LineMapper:
    """Maps line numbers in the working tree's files to line numbers in the same files at another commit."""

    def __init__(self, target):
        self.target = target
        self.identity = target is None or git('rev-parse', 'HEAD').stdout == git('rev-parse', target).stdout
        self.hunks = {}

    def _file_hunks(self, path):
        if path not in self.hunks:
            hunks = None
            # files absent from the target (generated, or renamed on the base branch) keep their numbering
            if git('cat-file', '-e', '%s:%s' % (self.target, path)).returncode == 0:
                diff = git('diff', '-U0', '--no-color', '--no-renames', 'HEAD', self.target, '--', path)
                hunks = [tuple(int(n) if n else 1 for n in m) for m in HUNK_RE.findall(diff.stdout.decode('utf-8', 'replace'))]
            self.hunks[path] = hunks
        return self.hunks[path]

    def map(self, path, line):
        if self.identity:
            return line
        hunks = self._file_hunks(path)
        if not hunks:
            return line

        mapped = line
        for old_start, old_count, new_start, new_count in hunks:
            # a zero count means the hunk sits after line <start>, not at it
            old_end = old_start + old_count if old_count > 0 else old_start + 1
            new_end = new_start + new_count if new_count > 0 else new_start + 1
            if line < old_start or (old_count == 0 and line == old_start):
                break
            if line < old_end:
                return max(new_start, 1)
            mapped = line - old_end + new_end
        return mapped


def escape_property(s):
    return s.replace('%', '%25').replace('\r', '%0D').replace('\n', '%0A').replace(':', '%3A').replace(',', '%2C')


def escape_data(s):
    return s.replace('%', '%25').replace('\r', '%0D').replace('\n', '%0A')


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    fixes_file = sys.argv[1]
    mapper = LineMapper(sys.argv[2] if len(sys.argv) == 3 else None)

    if not os.path.exists(fixes_file):
        print('%s does not exist; no clang-tidy issues to report.' % fixes_file)
        return 0
    with open(fixes_file, 'r') as f:
        doc = yaml.safe_load(f) or {}

    seen = set()
    count = 0
    for diag in doc.get('Diagnostics') or []:
        msg = diag.get('DiagnosticMessage') or {}
        file_path = msg.get('FilePath')
        if not file_path:
            continue

        # header diagnostics are repeated once per translation unit that includes the header
        key = (file_path, msg.get('FileOffset'), diag.get('DiagnosticName'))
        if key in seen:
            continue
        seen.add(key)

        loc = offset_to_line_col(file_path, msg.get('FileOffset', 0))
        if loc is None:
            print('Offset %s is out of range for %s' % (msg.get('FileOffset'), file_path), file=sys.stderr)
            continue
        line, col = loc

        path = os.path.relpath(file_path).replace(os.sep, '/')
        line = mapper.map(path, line)
        print('::error file=%s,line=%d,col=%d::%s' % (escape_property(path), line, col,
              escape_data('clang-tidy: %s (%s)' % (msg.get('Message', ''), diag.get('DiagnosticName', '')))))
        count += 1

    if count > 0:
        print('Found %d clang-tidy issues' % count)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
