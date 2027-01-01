<!-- SPDX-License-Identifier: MIT -->

# XTX vnode provider

`xb/xtx_vnode.h` is a standalone XNU provider candidate for the C8 firmware reader.

## File evidence

The reader accepts single-link regular files under trusted directories. It checks root ownership, modes and ACLs throughout the path. Lookup and open must identify the same vnode. File and volume IDs, mtime and ctime must remain stable across reads. Byte counts and SHA-256 digests must match the pins.

The reader refuses symlinks in any component, paths writable by group or others, any ACL, missing attributes, read errors and short or excess data. A failed entry rolls back the entire set.

## Lifetime

Zero-initialize `Source`, keep its address fixed and initialize its bridge. Give a dedicated sleepable worker exclusive access during `load`.

Stop admitting requests, call `stop` and join the worker. Cancellation is one-way and cannot interrupt filesystem operations. Drain all loans, unload any set published during the race and finalize the bridge exclusively.

## Checks

`tests/run_xtx_vnode.sh` runs synthetic SDMA and SMU host tests covering partial reads, refusals, cancellation, rollback and loan cleanup. Set `SANITIZE=1` for sanitizers.

Set `XTX_XNU=1`, `XNU` and `IOKIT_HEADERS` to add a compile-only XNU check. This test neither builds nor installs a driver. Filesystem support for all requested vnode attributes still needs verification in the guest kernel.
