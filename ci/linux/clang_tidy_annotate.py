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
    located = []
    unlocated = []
    for diag in doc.get('Diagnostics') or []:
        msg = diag.get('DiagnosticMessage') or {}
        file_path = msg.get('FilePath') or ''
        path = os.path.relpath(file_path).replace(os.sep, '/') if file_path else ''
        offset = msg.get('FileOffset', 0)
        text = 'clang-tidy: %s (%s)' % (msg.get('Message', ''), diag.get('DiagnosticName', ''))

        # header diagnostics are repeated once per translation unit that includes the header
        key = (path, offset, text)
        if key in seen:
            continue
        seen.add(key)

        loc = None
        if path:
            try:
                loc = offset_to_line_col(file_path, offset)
                if loc is None:
                    text += ' [offset %d is past the end of the file]' % offset
            except OSError as e:
                text += ' [could not read the file: %s]' % e.strerror
        if loc is None:
            unlocated.append((path, text))
        else:
            located.append((path, mapper.map(path, loc[0]), loc[1], text))

    count = len(located) + len(unlocated)
    if count == 0:
        return 0

    # GitHub draws only the first few error annotations of a step, so the total goes first
    print('::error::Found %d clang-tidy issues' % count)
    for path, text in sorted(unlocated):
        if path:
            print('::error file=%s::%s' % (escape_property(path), escape_data(text)))
        else:
            print('::error::%s' % escape_data(text))
    for path, line, col, text in sorted(located):
        print('::error file=%s,line=%d,col=%d::%s' % (escape_property(path), line, col, escape_data(text)))
    return 1


if __name__ == '__main__':
    sys.exit(main())
