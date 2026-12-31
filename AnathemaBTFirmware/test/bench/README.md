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
is a fault of the bench unless a real chip is shown to refuse.

Other makers, only from btmon traces people have posted (read 2026-12-31, nothing asked by us): all list 0c0d and answer 00.
Intel, Bluetooth 4.2, room for 5 (gist.github.com/mbolivar/d0ea16d55ffaf9d05482eea36175a967); Qualcomm, 4.1, room for 8 (gist.github.com/haampie/573d5cf82e38134d397a296ff3e26631);
MediaTek MT7622, room for 4 (lkml 2018-05, "Add new quirk for non-persistent setup settings"). Newer chips of these makers and Broadcom's: no trace found.
One refusal found: an ISSC adapter, 1131:1001, lists 0c0d and answers 0x11 (bbs.archlinux.org, topic 267998). It is not on our driver's list; what macOS does with that is untested.

Unread answers: a RESET (0c03) throws away every event the host has not read; a USB reset or a new configuration keeps them (a TP-Link UB500, asked over Linux's
usbfs on 2026-12-31, 12 of 12 rounds). A model of the USB side has to empty its queue at 0c03 and nowhere else, or a late reader gets answers no real chip still has.

`test_keys.py` checks both sides (`BENCH=` the folder with rootcanal, py and site).
