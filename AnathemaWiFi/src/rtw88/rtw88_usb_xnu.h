/* rtw88_usb_xnu.h: a Realtek USB stick for rtw89_xnu.cpp and the front end. Copyright (c) 2026 the Anathema project. SPDX-License-Identifier: BSD-3-Clause */
#pragma once
class IOService;
class IOUSBHostInterface;
bool rtw88_usb_open(IOUSBHostInterface *intf);		/* INTF is open already. False: one is in use, or its endpoints are not what we need */
void rtw88_usb_close(void);
void rtw88_usb_gone(IOService *intf);			/* from willTerminate(): nothing is sent any more, all transfers have ended */
