# Bluetooth bench: the air side of a simulated adapter

`air.sh DIR` starts rootcanal (the controller and the radio) and Bumble's devices; QEMU's `usb-btfw,air=DIR/hci.sock` is the USB side. Commands and switches: the head of `air.py`.
A switch is an empty file in `DIR`; it works at once.

## Where answers differ from rootcanal's, and which real chip they come from

| Command | Answer here | From | Old behaviour |
|---|---|---|---|
| Read_Stored_Link_Key (0c0d) | 00, room for 7 keys, none stored | a TP-Link UB500 (RTL8761BU), asked over Linux on 2026-12-31, 4 of 4, also as the first command after a reset | file `no-stored-keys`: 01, unknown command |
| Write_Stored_Link_Key (0c11) | 00, no key written | only its bit in the UB500's mask; the answer itself was not asked and no key is kept | file `no-stored-keys`: 01 |
| Delete_Stored_Link_Key (0c12) | rootcanal's own (00) | the UB500's mask has it too | same |
| Read_Local_Supported_Commands (1002) | octet 6 also has bits 5 and 6 | the UB500's mask | file `no-stored-keys`: rootcanal's mask |

Why it matters: on a slow first start macOS 27.3 sends 0c0d directly after the reset, before it has read the mask. Refused, that service process
reports the adapter as failed and Bluetooth stays off until macOS restarts (6 of 10 slowed first starts); answered like the UB500, 10 of 10 came on. A refusal
is a fault of the bench unless a real chip is shown to refuse. Other makers' chips have not been asked.

`test_keys.py` checks both sides (`BENCH=` the folder with rootcanal, py and site).
