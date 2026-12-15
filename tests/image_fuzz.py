"""Stream generated pixel and refusal checks to a native image test."""

import argparse
import subprocess


def run(codec, case):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('decoder')
    parser.add_argument('--seed', type=int, default=0)
    parser.add_argument('--cases', type=int, default=256)
    args = parser.parse_args()
    if args.seed < 0 or args.cases < 1:
        parser.error('seed must be nonnegative and cases must be positive')

    # Acknowledge each pair before sending the next so even a sanitizer exit
    # identifies one independently replayable seed. No corpus files are needed.
    with subprocess.Popen([args.decoder, '--generated'], stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE) as decoder:
        for seed in range(args.seed, args.seed + args.cases):
            try:
                decoder.stdin.write(case(seed))
                decoder.stdin.flush()
                response = decoder.stdout.readline()
            except BrokenPipeError:
                response = b''
            if response != b'OK\n':
                detail = response.decode(errors='replace').strip() or 'decoder stopped'
                raise SystemExit(f'{detail}; replay: make fuzz-{codec.lower()} '
                                 f'{codec}_FUZZ_SEED={seed} {codec}_FUZZ_CASES=1')
    if decoder.returncode:
        raise SystemExit(f'decoder exited with status {decoder.returncode}')
    print(f'{codec} fuzz: start seed {args.seed}, exact pixel checks: {args.cases}, '
          f'transactional refusals: {args.cases} PASS')
