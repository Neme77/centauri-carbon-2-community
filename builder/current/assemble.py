#!/usr/bin/env python3
"""Public entry point for offline assembly of the qualified Community 4.5 image."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent / 'core'))
from assemble_stock2203 import main

if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except Exception as error:
        print('STOP_ASSEMBLY_45: ' + str(error), file=sys.stderr)
        print('Keep inputs and scratch. No automatic retry or printer action.', file=sys.stderr)
        raise SystemExit(125)
