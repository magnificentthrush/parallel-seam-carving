# Project guidance

This is a C/POSIX-pthreads seam-carving project. Read [docs/CODEBASE_OVERVIEW.md](docs/CODEBASE_OVERVIEW.md) for the architecture, execution flow, synchronization rules, and verified commands before changing code.

Keep serial and parallel outputs exactly identical, preserve the ownership/barrier invariants, and run `make test` after implementation changes. Do not overwrite generated report artifacts unless the task explicitly asks for it.
