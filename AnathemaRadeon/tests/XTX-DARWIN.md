<!-- SPDX-License-Identifier: MIT -->
# Checking the C8 firmware set inside a Darwin guest

This optional userspace program exercises the file provider with actual
Darwin metadata, file descriptors and SHA-256 checks. It has no device
transport. It never installs firmware or invokes the kernel driver.

Build from AnathemaRadeon on Darwin with headers for O_NOFOLLOW_ANY and
AT_SYMLINK_NOFOLLOW_ANY. For a cross-build, replace cc with
`zig cc -target x86_64-macos`.

    cc -std=c11 -O2 -Wall -Wextra -Werror tests/xtx_darwin_files.c \
        ../shared/fw_check.c -o xtx-darwin-check

Run the resulting executable with its working directory set to a private
fixture root. Under that root, mirror the following relative directory.

    Library/Application Support/Anathema/Firmware/amdgpu

Use only the eleven uncompressed files listed in probe/xtx_c8_pins.h.
Keep firmware and its accompanying AMD notice outside the repository.
Use a dedicated guest test directory, with root-owned directories and
files, no group or other write permissions, no links and no extended
ACLs. An ordinary user-owned tree should fail the owner check. The
program requires read access only.

The test opens the fixture root once and resolves the provider's
fixed paths relative to that descriptor. Directory polling expires on
the first miss. The test rejects any extended ACL, including a deny-only
ACL. It reads from the same descriptor it examines before and after the
read. After closing the fixture, it takes each loan, checks that unloading
is busy, verifies the retained bytes again, and returns the loan. On both
refusal and successful unload, every lookup must fail and every allocation
must have been released.

Exit 0 means all loans passed. Exit 1 means the set was refused. Exit 2
indicates a fixture or lifecycle check failed. A pass cannot establish
that the production firmware directory exists, the XNU callbacks work,
or the PSP accepted an upload.

## Observed on Anathema 27.3.0, x86-64

The complete temporary fixture passed before and after these ten
independent refusals. Each case was restored before the next one.

- Missing SDMA file and missing final SMU file
- A symlink in place of the file and one in place of its parent directory
- A second hard link to the file
- A group-writable file and a group-writable directory
- An explicit ACL allowing read access
- A file owned by a non-root UID
- A FIFO in place of a regular file
