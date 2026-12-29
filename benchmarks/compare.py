"""Compare two large.ts images on Linux from the SDK root."""
import os
import statistics
import subprocess
import sys
import tempfile
from collections import defaultdict

before, after = sys.argv[1:3]
checker = sys.argv[3:] or ['modules/json/benchmarks/check.mjs']
times = [defaultdict(list), defaultdict(list)]
reference = None
for version in (0, 1, 1, 0):
    image = (before, after)[version]
    with tempfile.TemporaryFile() as output:
        process = subprocess.Popen(['build/ziran-run', image], stdout=output)
        _, status, usage = os.wait4(process.pid, 0)
        process.returncode = os.waitstatus_to_exitcode(status)
        if process.returncode:
            raise SystemExit(process.returncode)
        print(image, usage.ru_maxrss, 'KiB peak RSS')
        output.seek(0)
        rows = []
        for line in output:
            if line.startswith(b'['):
                rows.append(line)
            else:
                label, elapsed = line.split()
                times[version][label.decode()].append(float(elapsed) * 1000 / 12)
        if reference is None:
            reference = rows
            subprocess.run(['node', *checker],
                           input=b''.join(rows), check=True)
        elif rows != reference:
            raise ValueError('output changed')
for label in times[0]:
    samples = [run[label] for run in times]
    if any(len(group) != 10 for group in samples):
        raise ValueError(label)
    print(label, *(round(statistics.median(group), 2) for group in samples))
    # Sum five adjacent batches per process to reduce millisecond rounding.
    print('  process means (us)', *([round(statistics.mean(group[i:i + 5]), 2)
                                    for i in (0, 5)] for group in samples))
